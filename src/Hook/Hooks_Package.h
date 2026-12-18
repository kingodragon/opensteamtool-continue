#pragma once

#include "dllmain.h"

namespace Hooks_Package {
    // LoadPackage + CheckAppOwnership — patches the package store so that
    // user-supplied depots appear owned and accessible.
    void Install();
    void Uninstall();

    // Mark package 0 as changed and trigger CClientAppManager_ProcessPendingLicenseUpdates.
    void NotifyLicenseChanged();

    // Re-run the fake-package license refresh.  Called once after the UI has
    // come up: at that point Steam has finished loading PICS appinfo, so the
    // refresh can associate lua depots with their apps.  Running it earlier
    // races the appinfo cache rebuild.
    void RefreshLicenseNow();

    // Re-assert the fake package after steamclient applied the server's
    // license list (eMsg 780, sent right after CM login).  The list rebuild
    // invalidates the fake package's ownership state, which is what breaks
    // game launches while online ("error 54").  Verifies every configured
    // app is still present in package 0 (re-appends any that vanished), then
    // marks the license as changed and processes pending updates.
    void ReassertFakeLicenseAfterServerRefresh();

    // Run any deferred fake-license injection / mark-changed on the caller's
    // thread.  Called from the RecvPkt hook right after oRecvPkt, i.e. on the
    // client thread between Steam's own packet handlers — the only context in
    // which touching the license/package structures is safe.  Must never be
    // pumped from a foreign thread: Steam's license processing runs on the
    // client thread and a concurrent CUtlMemoryGrow crashes Steam.  Cheap
    // no-op when there is nothing deferred.
    void PumpDeferredLicenseWork();

    // SteamID64 of the signed-in account (0 while unknown).
    // Captured from genuine CheckAppOwnership results; falls back to
    // config/loginusers.vdf so the UI can present stored apps as owned
    // by the local account instead of a Steam Family loan.
    uint64 GetCurrentUserSteamID64();
}
