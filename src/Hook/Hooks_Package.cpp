#include "Hooks_Package.h"
#include "HookMacros.h"
#include "Hooks_SteamUI.h"
#include "dllmain.h"
#include "Utils/HookSupport/VehCommon.h"
#include <atomic>
#include <cstdlib>
#include <mutex>
#include <unordered_set>

namespace {
    RESOLVE_FUNC(CUtlMemoryGrow,               void*, CUtlVector<AppId_t>*, int);
    RESOLVE_FUNC(MarkLicenseAsChanged,         int64, void*, uint32, bool);
    RESOLVE_FUNC(ProcessPendingLicenseUpdates, bool,  void*);

    CAPTURE_THIS_FUNC(GetPackageInfo, PackageInfo*,g_pCPackageInfo,void* pThis, uint32 packageId, uint64 accessToken);
    
    void* g_pCUser = nullptr;
    PackageInfo* g_pInjectedPackageInfo = nullptr;
    bool  g_licenseInitialized = false;
    bool  g_licenseRefreshPending = false;

    // Serialises every mutation of the injected package's vectors and the
    // mark-changed/processing pair.  Entry points run on different threads
    // (CheckAppOwnership hooks, the install-time bootstrap loop, the
    // network-thread 780 reassert, the Lua file watcher) and a concurrent
    // CUtlMemoryGrow would corrupt the shared CUtlVector.
    std::recursive_mutex g_licenseMutex;

    constexpr PackageId_t kInjectedPackageId = 0;
    constexpr uint64_t kInjectedPkgAccessToken = 10660652434190618804ull;

    // SteamID64 = base + AccountID.  Every user account lives in the public
    // universe (EUniverse = 1), so the base is constant.
    constexpr uint64_t kSteamID64PublicBase = 76561197960265728ull;

    // Signed-in account.  AppOwnership only carries the 32-bit AccountID, so
    // that is what CheckAppOwnership can contribute; the UI needs the full
    // SteamID64 to compare against GetCurrentUser().strSteamID.
    std::atomic<uint64_t> g_currentUserSteamID64{0};

    bool MarkLicenseAsChangedAndProcessUpdates() {
        if (!g_pCUser || !oMarkLicenseAsChanged || !oProcessPendingLicenseUpdates) {
            LOG_PACKAGE_WARN("MarkLicenseAsChangedAndProcessUpdates: dependencies not ready, skipping");
            return false;
        }
        oMarkLicenseAsChanged(g_pCUser, kInjectedPackageId, true);
        oProcessPendingLicenseUpdates(g_pCUser);
        LOG_PACKAGE_DEBUG("MarkLicenseAsChangedAndProcessUpdates: marked package {} as changed and processed updates", kInjectedPackageId);
        return true;
    }

    void TryProcessPendingLicenseRefresh() {
        if (!g_licenseRefreshPending)
            return;
        std::lock_guard<std::recursive_mutex> lock(g_licenseMutex);
        if (MarkLicenseAsChangedAndProcessUpdates())
            g_licenseRefreshPending = false;
    }

    bool CUtlMemoryGrowWrap(CUtlVector<AppId_t>* pVec, int grow_size) {
        if (!oCUtlMemoryGrow) {
            LOG_PACKAGE_WARN("CUtlMemoryGrow: oCUtlMemoryGrow not ready, cannot grow");
            return false;
        }
        return oCUtlMemoryGrow(pVec, grow_size);
    }

    bool InitFakeLicenseOnce(PackageInfo* pPkg) {
        // check package status before injecting
        if (pPkg->Status != EPackageStatus::Available) {
            LOG_PACKAGE_WARN("InitFakeLicenseOnce: package status is not Available ({}), skipping injection", static_cast<int>(pPkg->Status));
            return false;
        }

        // Inject all depots from config into the fake license. 
        std::vector<AppId_t> appIds = LuaConfig::GetAllDepotIds();
        if (!appIds.empty()) {
            uint32 oldSize = pPkg->AppIdVec.m_Size;
            uint32 numToAdd = static_cast<uint32>(appIds.size());
            LOG_PACKAGE_INFO("InitFakeLicense(PackageId={}): adding {} apps, oldSize={}", kInjectedPackageId, numToAdd, oldSize);
            if (!CUtlMemoryGrowWrap(&pPkg->AppIdVec, numToAdd)) {
                LOG_PACKAGE_WARN("InitFakeLicense(PackageId={}): failed to grow AppId vector", kInjectedPackageId);
                return false;
            }
            for (uint32 i = 0; i < numToAdd; i++)
                pPkg->AppIdVec.m_Memory.m_pMemory[oldSize + i] = appIds[i];

            // Steam 1794536281 resolves the installable depot list from
            // PackageInfo::DepotIdVec, not AppIdVec.  Without mirroring the
            // set here, Steam reports the app as owned but finishes the
            // update with "0 mounted depots".
            uint32 oldDepotSize = pPkg->DepotIdVec.m_Size;
            if (!CUtlMemoryGrowWrap(&pPkg->DepotIdVec, numToAdd)) {
                LOG_PACKAGE_WARN("InitFakeLicense(PackageId={}): failed to grow DepotId vector", kInjectedPackageId);
                return false;
            }
            for (uint32 i = 0; i < numToAdd; i++)
                pPkg->DepotIdVec.m_Memory.m_pMemory[oldDepotSize + i] = appIds[i];
        }

        g_licenseInitialized = true;
        g_licenseRefreshPending = true;
        TryProcessPendingLicenseRefresh();
        return true;
    }

    bool TryInitFakeLicenseOnce() {
        std::lock_guard<std::recursive_mutex> lock(g_licenseMutex);
        if (g_licenseInitialized) return true;
        if(CAPTURE_READY(GetPackageInfo)){
            PackageInfo* pPkg = oGetPackageInfo(g_pCPackageInfo, kInjectedPackageId, kInjectedPkgAccessToken);
            if(!pPkg) {
                LOG_PACKAGE_WARN("TryInitFakeLicenseOnce: GetPackageInfo returned null for injected package");
                return false;
            }
            if(!g_pInjectedPackageInfo) g_pInjectedPackageInfo = pPkg;
            return InitFakeLicenseOnce(pPkg);
        }
        return false;
    }


    // Fallback used when no genuine CheckAppOwnership result has been seen
    // yet: config/loginusers.vdf stores the SteamID64 of every account that
    // has logged in on this machine, flagged with "MostRecent" "1".
    uint64_t ReadLoginUsersSteamID64() {
        std::string path = std::format("{}\\config\\loginusers.vdf", SteamInstallPath);
        std::ifstream file(path);
        if (!file) {
            LOG_PACKAGE_WARN("ReadLoginUsersSteamID64: cannot open {}", path);
            return 0;
        }

        const std::regex reId("^\\s*\"(\\d{16,18})\"\\s*$");
        const std::regex reMostRecent("\"MostRecent\"\\s*\"1\"");

        std::string line;
        uint64_t lastSeen = 0;
        uint64_t mostRecent = 0;
        while (std::getline(file, line)) {
            std::smatch m;
            if (std::regex_match(line, m, reId)) {
                lastSeen = std::strtoull(m[1].str().c_str(), nullptr, 10);
            } else if (lastSeen && std::regex_search(line, reMostRecent)) {
                mostRecent = lastSeen;
            }
        }
        uint64_t result = mostRecent ? mostRecent : lastSeen;
        LOG_PACKAGE_INFO("ReadLoginUsersSteamID64: resolved {} from loginusers.vdf", result);
        return result;
    }

    uint64_t ResolveCurrentUserSteamID64() {
        uint64_t cached = g_currentUserSteamID64.load(std::memory_order_acquire);
        if (cached)
            return cached;

        uint64_t resolved = ReadLoginUsersSteamID64();
        if (resolved)
            g_currentUserSteamID64.store(resolved, std::memory_order_release);
        return resolved;
    }


    HOOK_FUNC(CheckAppOwnership, bool, void* pObj, AppId_t appId, AppOwnership* pOwn) {
        if (!g_pCUser) {
            g_pCUser = pObj;
            LOG_PACKAGE_DEBUG("CheckAppOwnership: captured CUser {}", g_pCUser);
        }

        bool result = oCheckAppOwnership(pObj, appId, pOwn);

        // Learn the signed-in SteamID from a genuinely owned app: not one of
        // our injected ids, and not a Steam Family loan.
        if (result && pOwn && !LuaConfig::HasDepot(appId, false)
            && pOwn->SteamId32 && pOwn->bOwnsLicense
            && !pOwn->bBorrowed && !pOwn->bFamilyShared
            && !pOwn->bLicenseLocked && !pOwn->bLicensePending) {
            uint64_t steamID64 = kSteamID64PublicBase + pOwn->SteamId32;
            uint64_t previous = g_currentUserSteamID64.exchange(steamID64, std::memory_order_acq_rel);
            if (previous != steamID64)
                LOG_PACKAGE_INFO("CheckAppOwnership: signed-in SteamID64={} (learned from app {})", steamID64, appId);
        }

        TryInitFakeLicenseOnce();
        // Flush a mark-changed that a 780-driven reassert deferred because
        // the CUser (or the injection itself) was not ready at that point.
        TryProcessPendingLicenseRefresh();

        if (LuaConfig::HasDepot(appId,false)) {
            if (result && pOwn->ExistInPackageNums > 1) {
                // Actually owned — record so HasDepot excludes it going forward
                LuaConfig::MarkOwned(appId);
                pOwn->ReleaseState = EAppReleaseState::Released;
            } else {
                // Present the id as a normal, permanently owned retail licence.
                // steamui labels an app as a Steam Family loan when
                // strOwnerSteamID != current user AND bIsSubscribedTo, and the
                // borrowed/shared bits map straight into CSteamApp::OwnershipFlags.
                pOwn->PackageId    = kInjectedPackageId;
                pOwn->ReleaseState = EAppReleaseState::Released;
                pOwn->MasterSubscriptionAppID = 0;
                pOwn->TrialSeconds = 0;
                pOwn->TimeExpire   = 0;
                pOwn->bOwnsLicense            = true;
                pOwn->bLicenseExpired         = false;
                pOwn->bIsPermanent            = true;
                pOwn->bLowViolence            = false;
                pOwn->bFreeLicense            = false;
                pOwn->bRegionRestricted       = false;
                pOwn->bFromFreeWeekend        = false;
                pOwn->bLicenseLocked          = false;
                pOwn->bLicensePending         = false;
                pOwn->bRetailLicense          = false;
                pOwn->bAutoGrant              = false;
                pOwn->bLicensePermanent       = true;
                pOwn->bGuestPass              = false;
                pOwn->bBorrowed               = false;
                pOwn->bAnySiteLicense         = false;
                pOwn->bAllSiteLicenses        = false;
                pOwn->bAllActivationRequired  = false;
                pOwn->bFamilyShared           = false;
                const uint64_t steamID64 = ResolveCurrentUserSteamID64();
                if (steamID64)
                    pOwn->SteamId32 = static_cast<AccountID_t>(steamID64 & 0xFFFFFFFF);
                return true;
            }
        }
        return result;
    }
}

namespace Hooks_Package {
    uint64 GetCurrentUserSteamID64() {
        return ResolveCurrentUserSteamID64();
    }

    void PumpDeferredLicenseWork() {
        // Cheap fast path: RecvPkt calls this after every packet.
        if (g_licenseInitialized && !g_licenseRefreshPending)
            return;
        TryInitFakeLicenseOnce();
        TryProcessPendingLicenseRefresh();
    }

    void RefreshLicenseNow() {
        if (!MarkLicenseAsChangedAndProcessUpdates())
            LOG_PACKAGE_WARN("RefreshLicenseNow: license refresh not possible yet");
    }

    void ReassertFakeLicenseAfterServerRefresh() {
        // The server's license list (eMsg 780, right after CM login) rebuilds
        // the license map inside steamclient and invalidates the fake
        // package's ownership state — the cause of launch failures ("error
        // 54") while online.  Re-assert the fake package: make sure every
        // configured app is still present in package 0's vectors (re-append
        // any that the refresh dropped), then mark the license as changed so
        // pending updates rebuild ownership from the injected vectors.
        std::lock_guard<std::recursive_mutex> licenseLock(g_licenseMutex);
        if (!g_licenseInitialized) {
            // 780 arrived before the first CheckAppOwnership.  Do not just
            // skip: the launch task machine may already be waiting for the
            // license list to settle (a rungameid URL executed while Steam
            // is still logging on), so run the same injection the
            // CheckAppOwnership path performs, right now — after Steam's
            // own 780 handler has rebuilt the license state this is the
            // earliest the injected apps can survive.
            LOG_PACKAGE_DEBUG("ReassertFakeLicense: fake license not injected yet, injecting now");
            if (!TryInitFakeLicenseOnce())
                g_licenseRefreshPending = true; // retried by the next CheckAppOwnership
            return;
        }
        if (!CAPTURE_READY(GetPackageInfo)) {
            LOG_PACKAGE_WARN("ReassertFakeLicense: GetPackageInfo not ready, deferring");
            g_licenseRefreshPending = true;
            return;
        }

        PackageInfo* pPkg = oGetPackageInfo(g_pCPackageInfo, kInjectedPackageId, kInjectedPkgAccessToken);
        if (!pPkg) {
            LOG_PACKAGE_WARN("ReassertFakeLicense: GetPackageInfo returned null for injected package");
            return;
        }
        if (g_pInjectedPackageInfo != pPkg) {
            LOG_PACKAGE_INFO("ReassertFakeLicense: injected PackageInfo {} -> {} (recreated by license refresh?)",
                             static_cast<void*>(g_pInjectedPackageInfo), static_cast<void*>(pPkg));
            g_pInjectedPackageInfo = pPkg;
        }

        const std::vector<AppId_t> appIds = LuaConfig::GetAllDepotIds();

        auto isPresent = [](const CUtlVector<AppId_t>& vec, AppId_t id) {
            for (uint32 i = 0; i < vec.m_Size; ++i)
                if (vec.m_Memory.m_pMemory[i] == id)
                    return true;
            return false;
        };

        std::vector<AppId_t> missingApps, missingDepots;
        for (AppId_t id : appIds) {
            if (!isPresent(pPkg->AppIdVec, id))
                missingApps.push_back(id);
            if (!isPresent(pPkg->DepotIdVec, id))
                missingDepots.push_back(id);
        }

        if (!missingApps.empty()) {
            uint32 oldSize = pPkg->AppIdVec.m_Size;
            if (CUtlMemoryGrowWrap(&pPkg->AppIdVec, static_cast<int>(missingApps.size()))) {
                for (uint32 i = 0; i < missingApps.size(); ++i)
                    pPkg->AppIdVec.m_Memory.m_pMemory[oldSize + i] = missingApps[i];
                LOG_PACKAGE_INFO("ReassertFakeLicense: re-appended {} apps to AppIdVec (oldSize={})",
                                 missingApps.size(), oldSize);
            } else {
                LOG_PACKAGE_WARN("ReassertFakeLicense: failed to grow AppIdVec for {} apps", missingApps.size());
            }
        }
        if (!missingDepots.empty()) {
            uint32 oldSize = pPkg->DepotIdVec.m_Size;
            if (CUtlMemoryGrowWrap(&pPkg->DepotIdVec, static_cast<int>(missingDepots.size()))) {
                for (uint32 i = 0; i < missingDepots.size(); ++i)
                    pPkg->DepotIdVec.m_Memory.m_pMemory[oldSize + i] = missingDepots[i];
                LOG_PACKAGE_INFO("ReassertFakeLicense: re-appended {} depots to DepotIdVec (oldSize={})",
                                 missingDepots.size(), oldSize);
            } else {
                LOG_PACKAGE_WARN("ReassertFakeLicense: failed to grow DepotIdVec for {} depots", missingDepots.size());
            }
        }

        if (!MarkLicenseAsChangedAndProcessUpdates()) {
            LOG_PACKAGE_WARN("ReassertFakeLicense: license refresh not possible yet, deferring");
            g_licenseRefreshPending = true;
            return;
        }
        LOG_PACKAGE_INFO("ReassertFakeLicense: package {} re-asserted after server license refresh "
                         "({} apps / {} depots missing)",
                         kInjectedPackageId, missingApps.size(), missingDepots.size());
    }

    void Install() {
        RESOLVE_C(CUtlMemoryGrow);
        RESOLVE_C(MarkLicenseAsChanged);
        RESOLVE_C(ProcessPendingLicenseUpdates);

        ARM_CAPTURE_C(GetPackageInfo);

        HOOK_BEGIN();
        INSTALL_HOOK_C(CheckAppOwnership);
        HOOK_END();

        // NOTE: deliberately no background bootstrap thread here.  Steam's
        // license/package processing runs on the client thread; injecting
        // from a foreign thread races it and crashes Steam (observed in the
        // first seconds after CM logon).  Deferred injection instead runs on
        // the client thread itself via Hooks_Package::PumpDeferredLicenseWork
        // (called from the RecvPkt hook) and from the CheckAppOwnership hook.
    }

    void Uninstall() {
        UNHOOK_BEGIN();
        UNINSTALL_HOOK_C(CheckAppOwnership);
        UNHOOK_END();
    }

    void NotifyLicenseChanged() {
        std::lock_guard<std::recursive_mutex> licenseLock(g_licenseMutex);
        PackageInfo* pPkg = g_pInjectedPackageInfo;
        if (!pPkg) {
            LOG_PACKAGE_WARN("NotifyLicenseChanged: injected PackageInfo not ready, cannot notify");
            return;
        }

        // ── Remove depots that were unloaded ──
        std::vector<AppId_t> removals = LuaConfig::TakePendingRemovals();
        LOG_PACKAGE_DEBUG("NotifyLicenseChanged: processing {} removals", removals.size());
        uint32_t removedCount = 0;
        for (AppId_t id : removals) {
            if (pPkg->AppIdVec.FindAndFastRemove(id)) {
                ++removedCount;
                LOG_PACKAGE_DEBUG("NotifyLicenseChanged: removed AppId {}", id);
            }else {
                LOG_PACKAGE_WARN("NotifyLicenseChanged: AppId {} not found in package AppIdVec during removal", id);
            }
        }

        // ── Add depots that are newly loaded ──
        std::vector<AppId_t> additions = LuaConfig::TakePendingAdditions();
        std::unordered_set<AppId_t> addedIds;
        LOG_PACKAGE_DEBUG("NotifyLicenseChanged: processing {} additions", additions.size());
        if (!additions.empty()) {
            uint32_t oldSize = pPkg->AppIdVec.m_Size;
            if (CUtlMemoryGrowWrap(&pPkg->AppIdVec, additions.size())) {
                // An applied addition invalidates any UI removal that has not
                // reached the UI thread yet.
                for (AppId_t id : additions)
                    Hooks_SteamUI::CancelRemoval(id);

                for (size_t i = 0; i < additions.size(); ++i) {
                    pPkg->AppIdVec.m_Memory.m_pMemory[oldSize + i] = additions[i];
                    addedIds.insert(additions[i]);
                    LOG_PACKAGE_DEBUG("NotifyLicenseChanged: inserted AppId {} at [{}]", additions[i], oldSize + i);
                }
            }else {
                LOG_PACKAGE_WARN("NotifyLicenseChanged: failed to grow AppId vector for additions");
            }
        }

        if (addedIds.empty() && removedCount == 0) {
            LOG_PACKAGE_DEBUG("NotifyLicenseChanged: no changes");
            return;
        }

        // Mark package 0 as changed and trigger library refresh.
        if (!MarkLicenseAsChangedAndProcessUpdates()) {
            LOG_PACKAGE_WARN("NotifyLicenseChanged: failed to mark license as changed");
            return;
        }
        LOG_PACKAGE_INFO("NotifyLicenseChanged: {} added, {} removed", addedIds.size(), removedCount);

        // Queue UI removals for the main-thread RunFrame hook to drain.
        // Never touch MarkAppChange from this (FileWatcher) thread.
        size_t queuedRemovalCount = 0;
        for (AppId_t id : removals) {
            // ParseFile unloads the old file before parsing the replacement.
            // Do not queue that transient removal when the id was added again.
            if (!addedIds.contains(id)) {
                Hooks_SteamUI::QueueRemoval(id);
                ++queuedRemovalCount;
            }
        }
        LOG_PACKAGE_DEBUG("NotifyLicenseChanged: queued {} UI removals, skipped {} transient removals",
                          queuedRemovalCount, removals.size() - queuedRemovalCount);
    }
}
