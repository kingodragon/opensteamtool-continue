#include "Hooks_Manifest.h"
#include "Hooks_Package.h"
#include "HookMacros.h"
#include "dllmain.h"
#include <format>
#include <cstring>

extern "C" __declspec(dllimport) void __stdcall Sleep(unsigned long dwMilliseconds);

// ═══════════════════════════════════════════════════════════════════
//  Manifest override hooks:
//    BuildDepotDependency — patches depot entries' gid/size directly
//      in the output vector (replaces the old KV-tree approach).
// ═══════════════════════════════════════════════════════════════════
namespace {

    // Re-entrancy guard: the in-place license refresh below can end up
    // calling back into BuildDepotDependency on the same thread.
    thread_local bool t_bddRecovery = false;

    std::string DepotEntryDebug(const DepotEntry& e) {
        return std::format("DepotId={} AppId={} Gid={} Size={} Dlc={} Lcs={} Carry={} Shared={}",
            e.DepotId, e.AppId, e.ManifestGid, e.ManifestSize, e.DlcAppId,
            (int)e.LcsRequired, (int)e.bNotNewTarget, (int)e.SharedInstall);
    }

    // ── First-update depot synthesis ─────────────────────────────────
    //
    // BuildDepotDependency only includes a depot when (a) some license
    // grants it (the per-user depot→licenses tree) or (b) the depot is
    // already in the app's active depot list (ACF InstalledDepots).
    // For a lua app whose first update never completed, the ACF has no
    // InstalledDepots, and the tree is only (re)built when Steam's own
    // license processing detects a depot delta — which does not happen
    // in sessions where the injected license is unchanged, so BDD
    // returns 0 depots and the scheduler aborts the update with
    // "Invalid content configuration" until Steam's periodic processing
    // finally associates the depots minutes later (the self-heal cycle).
    //
    // Recovery: rebuild the missing entries with Steam's own builder
    // from appinfo — byte-identical to what BDD appends once the
    // association exists (depots/<id>/manifests/<branch>/{gid,size}).
    // steamclient64.dll build 1797911173 (sha 86733271…):
    //   0x5A8020 GetAppBranchKV(mgr, appId, &kv, branch, &flag)
    //   0x59CD20 BuildManifestInfo({u32 depot; u64 gid; u64 size}*,
    //                              depotsKv, branch)     -> gid != 0
    //   0x5A8840 CUtlVector<DepotEntry>::GrowVector(vector, numToAdd)
    //   0xE692F0 KeyValues::FindKey   0xE6A1A0 KeyValues::GetInt
    //   0xE69880/0xE699D0/0xE69990 child iteration, 0xE70790 dtor
    using FnKvChild_t       = void*(__fastcall*)(const void*);
    using FnKvName_t        = const char*(__fastcall*)(const void*);
    using FnKvDtor_t        = void(__fastcall*)(void*);
    using FnGetBranchKVF_t  = bool(__fastcall*)(void*, AppId_t, void**, const char*, bool*);
    using FnBuildManifest_t = bool(__fastcall*)(void*, void*, const char*);
    using FnGrowVector_t    = void(__fastcall*)(CUtlVector<DepotEntry>*, int);
    using FnKvFind_t        = void*(__fastcall*)(const void*, const char*);
    using FnKvGetInt_t      = int(__fastcall*)(const void*, uint32, uint32);

    bool SynthesizeDepotsFromAppInfo(void* pUserAppMgr, AppId_t AppId,
                                     CUtlVector<DepotEntry>* pDepotInfo) {
        if (!client_hModule || !pUserAppMgr || !pDepotInfo) return false;
        char* base = reinterpret_cast<char*>(client_hModule);
        auto getBranchKV = reinterpret_cast<FnGetBranchKVF_t>(base + 0x5A8020);
        auto buildInfo   = reinterpret_cast<FnBuildManifest_t>(base + 0x59CD20);
        auto growVector  = reinterpret_cast<FnGrowVector_t>(base + 0x5A8840);
        auto kvFind      = reinterpret_cast<FnKvFind_t>(base + 0xE692F0);
        auto kvGetInt    = reinterpret_cast<FnKvGetInt_t>(base + 0xE6A1A0);
        auto firstSub    = reinterpret_cast<FnKvChild_t>(base + 0xE69880);
        auto nextKey     = reinterpret_cast<FnKvChild_t>(base + 0xE699D0);
        auto getName     = reinterpret_cast<FnKvName_t>(base + 0xE69990);
        auto kvDtor      = reinterpret_cast<FnKvDtor_t>(base + 0xE70790);

        void* kv = nullptr;
        bool lcsFlag = false;
        if (!getBranchKV(pUserAppMgr, AppId, &kv, "public", &lcsFlag) || !kv)
            return false;

        constexpr int kMaxEntries = 64;
        DepotEntry buf[kMaxEntries];
        int n = 0;
        for (const void* child = firstSub(kv); child && n < kMaxEntries; child = nextKey(child)) {
            const char* nm = getName(child);
            if (!nm || !*nm) continue;
            bool digits = true;
            for (const char* p = nm; *p; ++p)
                if (*p < '0' || *p > '9') { digits = false; break; }
            if (!digits) continue;
            uint32_t depotId = 0;
            for (const char* p = nm; *p; ++p) depotId = depotId * 10 + (*p - '0');

            // Only synthesize depots OST can actually deliver: registered in
            // the user's lua (license intent) AND with a depot decryption
            // key.  Steam's own association is license-driven, so its plans
            // never contain more than the lua asks for; without this filter
            // the synthesized plan would include every platform depot from
            // appinfo (e.g. Satisfactory's Linux-only 526872), and Steam
            // cancels the whole update with
            // "Failed to initialize depot … (Missing decryption key)".
            if (!LuaConfig::HasDepot(depotId, false)) continue;
            if (LuaConfig::GetDecryptionKey(depotId).empty()) continue;

            // Steam's own manifest reader: depots/<id>/manifests/public.
            // Returns false for config-only (shared-install) depots, which
            // reach pSharedDepotInfo through Steam's own path instead.
            uint8_t mi[0x18] = {};   // {u32 depotId; u64 gid; u64 size}
            *reinterpret_cast<uint32_t*>(mi) = depotId;
            if (!buildInfo(mi, kv, "public")) continue;

            DepotEntry& e = buf[n];
            e.DepotId       = depotId;
            e.AppId         = AppId;
            e.ManifestGid   = *reinterpret_cast<uint64_t*>(mi + 8);
            e.ManifestSize  = *reinterpret_cast<uint64_t*>(mi + 0x10);
            void* dlcNode   = kvFind(child, "dlcappid");
            e.DlcAppId      = dlcNode ? static_cast<uint32_t>(kvGetInt(dlcNode, 0, 0)) : 0;
            e.LcsRequired   = lcsFlag ? 1 : 0;
            e.bNotNewTarget = 0;
            e.SharedInstall = 0;
            ++n;
        }
        kvDtor(kv);
        if (n == 0) return false;

        // GrowVector bumps m_Size by n and reallocs with the correct
        // 32-byte element size (the resolved CUtlMemoryGrow pattern is
        // the AppId_t instantiation and would undersize this buffer).
        uint32 oldCount = pDepotInfo->m_Size;
        growVector(pDepotInfo, n);
        memcpy(pDepotInfo->m_Memory.m_pMemory + oldCount, buf,
               static_cast<size_t>(n) * sizeof(DepotEntry));
        return true;
    }
    // ──────────────────────────────────────────────────────────────────

    HOOK_FUNC(BuildDepotDependency, bool, void* pUserAppMgr, AppId_t AppId,
              void* pUserConfig, CUtlVector<DepotEntry>* pDepotInfo,
              CUtlVector<DepotEntry>* pSharedDepotInfo, void* pSteamApp,
              uint32* pBuildId, bool* pbBetaFallback)
    {
        const bool isLuaApp = LuaConfig::HasDepot(AppId, false);

        bool result = oBuildDepotDependency(pUserAppMgr, AppId, pUserConfig,
            pDepotInfo, pSharedDepotInfo, pSteamApp, pBuildId, pbBetaFallback);

        // An empty depot list makes Steam's updater "commit" 0 files, mark the
        // app Fully Installed with SizeOnDisk=0 and uninstall it minutes later
        // ("Files Missing").  It happens when the fake package's depots were
        // never associated with the app — the license processing that builds
        // that association runs once at startup, before PICS appinfo is ready,
        // and Steam never retries it on its own; the scheduler then parks the
        // update with "Invalid content configuration" and stops calling us.
        //
        // Recovery: keep THIS update alive (it stays in "Reconfiguring") and
        // periodically re-run the license refresh + BuildDepotDependency until
        // appinfo has been delivered and the depots appear.  All 6 call sites
        // of BuildDepotDependency merely test the bool return, so bailing out
        // after the timeout is still safe: the ACF is left untouched.
        // Shared-depot entries do not count: they are dependencies of 228980,
        // not installable content of this app.
        //
        // When appinfo is already cached but the depot→license association
        // is still missing, SynthesizeDepotsFromAppInfo fills the list
        // immediately instead of waiting out Steam's periodic processing,
        // so the very first update attempt proceeds to Downloading.
        if (isLuaApp && pDepotInfo && pDepotInfo->m_Size == 0) {
            if (t_bddRecovery) {
                LOG_MANIFEST_WARN("BuildDepotDependency: AppId={} empty depot list during license recovery, aborting update", AppId);
                return false;
            }

            t_bddRecovery = true;
            bool synthesized = false;
            for (int attempt = 0; attempt < 18 && pDepotInfo->m_Size == 0; ++attempt) {
                if (attempt > 0) {
                    ::Sleep(5000);
                    Hooks_Package::RefreshLicenseNow();
                    result = oBuildDepotDependency(pUserAppMgr, AppId, pUserConfig,
                        pDepotInfo, pSharedDepotInfo, pSteamApp, pBuildId, pbBetaFallback);
                }
                if (pDepotInfo->m_Size > 0) break;
                if (SynthesizeDepotsFromAppInfo(pUserAppMgr, AppId, pDepotInfo)) {
                    synthesized = true;
                    break;
                }
            }
            t_bddRecovery = false;

            if (pDepotInfo->m_Size > 0) {
                LOG_MANIFEST_INFO("BuildDepotDependency: AppId={} recovered, {} depots{}",
                    AppId, pDepotInfo->m_Size,
                    synthesized ? " (synthesized from appinfo)" : " after license refresh");
            } else {
                LOG_MANIFEST_WARN("BuildDepotDependency: AppId={} still has 0 depots after 90s, aborting update to avoid an empty install", AppId);
                return false;
            }
        }

        LOG_MANIFEST_TRACE("BuildDepotDependency: AppId={} pUserConfig=0x{:X} result={} pSteamApp=0x{:X} pBuildId={} pbBetaFallback={}",
            AppId, (uintptr_t)pUserConfig, result, (uintptr_t)pSteamApp,
            pBuildId ? *pBuildId : 0, pbBetaFallback ? *pbBetaFallback : false);
        if (pDepotInfo) {
            LOG_MANIFEST_TRACE("pDepotInfo->nCount={}", pDepotInfo->m_Size);
            for (uint32 i = 0; i < pDepotInfo->m_Size; ++i) {
                LOG_MANIFEST_TRACE("  [{}] {}", i, DepotEntryDebug(pDepotInfo->m_Memory.m_pMemory[i]));
            }
        }
        if (pSharedDepotInfo) {
            LOG_MANIFEST_TRACE("pSharedDepotInfo->nCount={}", pSharedDepotInfo->m_Size);
            for (uint32 i = 0; i < pSharedDepotInfo->m_Size; ++i) {
                LOG_MANIFEST_TRACE("  shared[{}] {}", i, DepotEntryDebug(pSharedDepotInfo->m_Memory.m_pMemory[i]));
            }
        }

        if (!result) return result;

        const auto& overrides = LuaConfig::GetManifestOverrides();
        if (overrides.empty()) return result;

        if (pDepotInfo && pDepotInfo->m_Size) {
            for (uint32 i = 0; i < pDepotInfo->m_Size; ++i) {
                DepotEntry& e = pDepotInfo->m_Memory.m_pMemory[i];
                auto it = overrides.find(e.DepotId);
                if (it != overrides.end()) {
                    // if size=0 in the override, keep the original size(affects download display but not the actual download)
                    uint64_t newSize = it->second.size ? it->second.size : e.ManifestSize;
                    LOG_MANIFEST_INFO("BuildDepotDependency: patching depot {} gid={}->{} size={}->{}",
                        e.DepotId, e.ManifestGid, it->second.gid,
                        e.ManifestSize, newSize);
                    e.ManifestGid  = it->second.gid;
                    e.ManifestSize = newSize;
                }
            }
        }
        return result;
    }

} // anonymous namespace

namespace Hooks_Manifest {

    void Install() {
        HOOK_BEGIN();
        INSTALL_HOOK_C(BuildDepotDependency);
        HOOK_END();
    }

    void Uninstall() {
        UNHOOK_BEGIN();
        UNINSTALL_HOOK(BuildDepotDependency);
        UNHOOK_END();
    }
}
