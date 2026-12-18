#include "Hooks_SteamUI.h"
#include "Hooks_Package.h"
#include "HookManager.h"
#include "HookMacros.h"
#include "dllmain.h"
#include "steam_messages.pb.h"
#include "Utils/HookSupport/VehCommon.h"
#include <atomic>
#include <mutex>
#include <unordered_set>
#include <vector>

namespace
{
    RESOLVE_FUNC(RepeatedFieldUint32_Add, void, void* field, const uint32* value);

    void* g_pController = nullptr;

    // One-shot: by the time steamui builds overviews, PICS appinfo has
    // finished loading, so a license refresh can associate lua depots with
    // their apps (and trigger "config changed : added depots ...").
    std::atomic<bool> g_licenseRefreshDone{false};

    CAPTURE_THIS_FUNC(MarkAppChange,void*,g_pAppChangeSource,void* pThis,AppId_t appId, EAppChangeFlags changeFlags);

    // Present user-supplied ids as permanently owned by the signed-in
    // account.  steamui shows "Shared from your Steam Family library" when
    // strOwnerSteamID != GetCurrentUser().strSteamID AND bIsSubscribedTo, and
    // the shared/borrowed bits from AppOwnership land in OwnershipFlags.
    // Both values are read back out of this CSteamApp, so normalising it
    // here covers the library grid and the app properties page.
    void NormalizeOwnedApp(CSteamApp *pApp)
    {
        if (!pApp || !LuaConfig::HasDepot(pApp->nAppID, false))
            return;

        pApp->OwnershipFlags = static_cast<EAppOwnershipFlags>(
            k_EAppOwnershipFlags_OwnsLicense | k_EAppOwnershipFlags_LicensePermanent);

        const uint64 steamID64 = Hooks_Package::GetCurrentUserSteamID64();
        if (steamID64)
            pApp->SteamID.SetFromUint64(steamID64);

        // +0x14/_unknown1: bit 0 = bIsSubscribedTo, bit 8 (+0x15 bit 0) =
        // bIsExcludedFromSharing.  Leaving the excluded bit set makes the
        // properties page advertise "Steam Family Sharing is not supported".
        pApp->_unknown1 &= static_cast<uint16>(~0x0100u);

        LOG_STEAMUI_TRACE("NormalizeOwnedApp: appId={} flags=0x{:X} steamID={}",
                          pApp->nAppID, static_cast<uint32>(pApp->OwnershipFlags),
                          pApp->SteamID.ConvertToUint64());
    }

    HOOK_FUNC(GetAppByID, CSteamApp*, void* pThis, AppId_t appId, bool bCreate)
    {
        if (!g_pController)
            g_pController = pThis;
        CSteamApp *pApp = oGetAppByID(pThis, appId, bCreate);
        NormalizeOwnedApp(pApp);
        return pApp;
    }

    HOOK_FUNC(FillInAppOverview, void *, void *pThis, void *pAppOverview, CSteamApp *pApp)
    {
        if (!g_licenseRefreshDone.exchange(true))
            Hooks_Package::RefreshLicenseNow();

        if (pApp && LuaConfig::HasDepot(pApp->nAppID, false))
        {
            NormalizeOwnedApp(pApp);

            uint32_t t = LuaConfig::GetPurchaseTime(pApp->nAppID);
            if (t)
            {
                pApp->PurchasedTime = t;
                LOG_STEAMUI_TRACE("FillInAppOverview: set PurchasedTime={} for appId={}",
                                  pApp->PurchasedTime, pApp->nAppID);
            }
        }
        return oFillInAppOverview(pThis, pAppOverview, pApp);
    }


    // Apps to drop from the library: queued off-thread, marked on the UI thread.
    std::mutex g_removalMutex;
    std::vector<AppId_t> g_pendingRemovals;
    std::unordered_set<AppId_t> g_removedAppIds;

    // A full rebuild never lists removed_appid for apps still in the map
    // so re-assert our set after the snapshot is built.
    HOOK_FUNC(BuildCompleteAppOverviewChange, void, void *pController,
              CAppOverview_Change *pChange, void *optionalCallbackSlot)
    {
        oBuildCompleteAppOverviewChange(pController, pChange, optionalCallbackSlot);
        std::lock_guard<std::mutex> lock(g_removalMutex);
        if (pChange && !g_removedAppIds.empty() && oRepeatedFieldUint32_Add)
        {
            auto* field = pChange->mutable_removed_appid();
            for (AppId_t appId : g_removedAppIds){
                oRepeatedFieldUint32_Add(field, &appId);
            }
            LOG_STEAMUI_DEBUG("BuildCompleteAppOverviewChange: appended {} removed_appid entries",
                              g_removedAppIds.size());
        }
    }


    // Clearing ownership makes ShouldShowAppInLibrary() false (delta drops it,
    // the full snapshot skips it); MarkAppChange triggers the flush.
    HOOK_FUNC(CSteamUIAppControllerRunFrame, void *, void *pController)
    {
        if (g_pController && oGetAppByID && CAPTURE_READY(MarkAppChange))
        {
            std::vector<AppId_t> draining;
            {
                std::lock_guard<std::mutex> lock(g_removalMutex);
                draining.swap(g_pendingRemovals);
            }
            for (AppId_t appId : draining)
            {
                if (LuaConfig::IsOwned(appId))
                {
                    LOG_STEAMUI_DEBUG("RunFrame: appId {} is owned again, skipping removal", appId);
                    continue;
                }
                if (CSteamApp *pApp = oGetAppByID(g_pController, appId, false))
                {
                    // Only remove from the library if it's not already uninstalled
                    pApp->OwnershipFlags = k_EAppOwnershipFlags_None;
                    if(pApp->AppStateFlags == k_EAppStateUninstalled){
                        std::lock_guard<std::mutex> lock(g_removalMutex);
                        g_removedAppIds.insert(appId);
                    }
                }
                
                oMarkAppChange(g_pAppChangeSource, appId, EAppChangeFlags::AppInfoOrConfig);
            }
        }
        return oCSteamUIAppControllerRunFrame(pController);
    }
}

namespace Hooks_SteamUI
{
    void Install()
    {
        ARM_CAPTURE_U(MarkAppChange);

        RESOLVE_U(RepeatedFieldUint32_Add);

        HOOK_BEGIN();
        INSTALL_HOOK_U(GetAppByID);
        INSTALL_HOOK_U(FillInAppOverview);
        INSTALL_HOOK_U(BuildCompleteAppOverviewChange);
        INSTALL_HOOK_U(CSteamUIAppControllerRunFrame);
        HOOK_END();
    }

    void Uninstall()
    {
        UNHOOK_BEGIN();
        UNINSTALL_HOOK(GetAppByID);
        UNINSTALL_HOOK(FillInAppOverview);
        UNINSTALL_HOOK(BuildCompleteAppOverviewChange);
        UNINSTALL_HOOK(CSteamUIAppControllerRunFrame);
        UNHOOK_END();
    }

    void QueueRemoval(AppId_t appId)
    {
        std::lock_guard<std::mutex> lock(g_removalMutex);
        g_pendingRemovals.push_back(appId);
    }

    void CancelRemoval(AppId_t appId)
    {
        std::lock_guard<std::mutex> lock(g_removalMutex);
        std::erase(g_pendingRemovals, appId);
        g_removedAppIds.erase(appId);
    }
}
