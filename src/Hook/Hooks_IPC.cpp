#include "dllmain.h"
#include "Hooks_IPC.h"
#include "Hooks_IPC_ISteamUser.h"
#include "Hooks_IPC_ISteamUtils.h"
#include "HookMacros.h"
#include "Hooks_Misc.h"
#include "Pipe/PipeManager.h"
#include "Utils/Support/FnvHash.h"
#include "Utils/SteamMetadata/IPCLoader.h"

namespace {

    RESOLVE_FUNC(GetPipeClient, CPipeClient*, void* pEngine, HSteamPipe hSteamPipe);

    static CPipeClient* GetPipe(void* pServer, HSteamPipe hSteamPipe) {
        return oGetPipeClient ? oGetPipeClient(pServer, hSteamPipe) : nullptr;
    }

    //  Handler dispatch table
    struct ResolvedHandler {
        EIPCInterface         interfaceID;
        uint32                funcHash;
        std::string           name;       // "IClientUser::GetSteamID" — for logs
        uint32                fencepost;
        uint32                argc;
        uint32                wrapperRva; // client wrapper embedding the real wire funcHash
        IPCHandlerFn          pre;
        IPCHandlerFn          post;

        ResolvedHandler(const IPCHandlerEntry& entry, const IPCLoader::Method& method)
            : interfaceID(method.interfaceID),
              funcHash(method.funcHash),
              name(std::string(entry.interfaceName) + "::" + entry.methodName),
              fencepost(method.fencepost),
              argc(method.argc),
              wrapperRva(method.wrapperRva),
              pre(entry.pre),
              post(entry.post) {}

        std::string DebugString() const {
            return std::format("{} -> hash=0x{:08X} fencepost=0x{:08X} argc={}",
                name, funcHash, fencepost, argc);
        }
    };
    std::vector<ResolvedHandler> g_Handlers;

    // wire funcHash -> handler (nullptr = no match). Learned once per hash;
    // valid for the lifetime of the loaded steamclient binary.
    std::unordered_map<uint32, ResolvedHandler*> g_wireHashCache;

    // The client wrapper for each method serializes its real funcHash as an
    // imm32 (verified: GetAppID writes 0x09607EC2 @+0x6A, GetAppOwnershipTicket
    // ExtendedData writes 0xC7E71244 @+0x22B). Published toml constants have
    // gone stale before, so unknown wire hashes are resolved by scanning the
    // registered methods' wrappers.
    constexpr size_t kWrapperScanWindow = 0x800;

    static bool WrapperContainsHash(const ResolvedHandler& handler, uint32 funcHash) {
        if (!handler.wrapperRva || !client_hModule) return false;
        const auto* bytes = reinterpret_cast<const uint8*>(
            reinterpret_cast<uintptr_t>(client_hModule) + handler.wrapperRva);
        for (size_t i = 0; i + sizeof(uint32) <= kWrapperScanWindow; ++i) {
            uint32 value;
            std::memcpy(&value, bytes + i, sizeof(value));
            if (value == funcHash) return true;
        }
        return false;
    }

    static ResolvedHandler* FindHandler(EIPCInterface iface, uint32 funcHash) {
        for (auto& e : g_Handlers) {
            if (e.interfaceID == iface && e.funcHash == funcHash) return &e;
        }

        // toml funcHash mismatched: consult (and learn) the wrapper-scan result.
        auto cached = g_wireHashCache.find(funcHash);
        if (cached != g_wireHashCache.end()) return cached->second;

        ResolvedHandler* match = nullptr;
        for (auto& e : g_Handlers) {
            if (e.interfaceID != iface) continue;
            if (WrapperContainsHash(e, funcHash)) {
                if (match && match != &e) {
                    LOG_IPC_WARN("FindHandler: funcHash 0x{:08X} matches multiple wrappers ({} and {}), skipping",
                                 funcHash, match->name, e.name);
                    match = nullptr;
                    break;
                }
                match = &e;
            }
        }

        if (match) {
            LOG_IPC_DEBUG("FindHandler: wire funcHash 0x{:08X} resolved to {} via wrapper scan "
                          "(toml hash 0x{:08X} stale)", funcHash, match->name, match->funcHash);
        }
        g_wireHashCache.emplace(funcHash, match);
        return match;
    }

    struct IPCDispatch {
        CPipeClient*     pipe = nullptr;
        ResolvedHandler* handler = nullptr;

        bool enabled() const {
            return pipe && handler;
        }

        std::string DebugString() const {
            return std::format("{} {}",pipe ? pipe->DebugString() : "null",
                                handler ? handler->DebugString() : "null");
        }
    };

    static IPCDispatch ResolveDispatch(void* pServer,HSteamPipe hSteamPipe,CUtlBuffer* pRead)
    {
        IPCDispatch dispatch{};
        dispatch.pipe = GetPipe(pServer, hSteamPipe);
        if (!dispatch.pipe) {
            LOG_IPC_TRACE("ResolveDispatch: no pipe client for handle {}", hSteamPipe);
            return dispatch;
        }

        // We only care about InterfaceCall messages
        IPCMessages::IPCRequest request{pRead};
        if (!request.ok()) {
            LOG_IPC_DEBUG("ResolveDispatch: {} request too small ({} bytes)",
                          dispatch.pipe->DebugString(), IPCMessages::detail::BufferBytes(pRead).size());
            return dispatch;
        }
        if (request.command() != EIPCCommand::InterfaceCall) {
            LOG_IPC_TRACE("ResolveDispatch: {} {}", dispatch.pipe->DebugString(), request.DebugString());
            return dispatch;
        }

        // Ignore calls when appId is not resolved or not in Lua config.
        // Prefer the engine's per-pipe appid; fall back to the appid recorded
        // at handshake time because GetAppIDForCurrentPipe can't be resolved
        // on newer steamclient builds (leaving ResolveAppId() at 0, which
        // silently black-holed every InterfaceCall).
        const AppId_t appId = Hooks_Misc::ResolveAppIdForPipe(dispatch.pipe);
        if (!LuaConfig::HasDepot(appId)) {
            LOG_IPC_DEBUG("ResolveDispatch: {} InterfaceCall dropped (appid={} not tracked)",
                          dispatch.pipe->DebugString(), appId);
            return dispatch;
        }

        // Parse out the interface call header to find the handler
        IPCMessages::IPCInterfaceCall call{request.body()};
        if (!call.ok()) {
            LOG_IPC_DEBUG("ResolveDispatch: {} InterfaceCall body too small ({} bytes)",
                          dispatch.pipe->DebugString(), request.body().size());
            return dispatch;
        }

        // Lookup handler by interface ID + method hash
        dispatch.handler = FindHandler(call.interfaceID(), call.funcHash());
        if (!dispatch.handler) {
            LOG_IPC_DEBUG("ResolveDispatch: {} no handler for {}",
                          dispatch.pipe->DebugString(), call.DebugString());
            return dispatch;
        }

        LOG_IPC_DEBUG("Resolved IPC handler: {}", dispatch.DebugString());
        return dispatch;
    }

    static void HandleHandshake(void* pServer, HSteamPipe hSteamPipe,CUtlBuffer* pRead)
    {
        IPCMessages::IPCRequest request{pRead};
        if (!request.ok()|| request.command() != EIPCCommand::Handshake) return;
        IPCMessages::IPCHandshakeReq handshake{request.body()};
        if(!handshake.ok()) return;

        CPipeClient* pipe = GetPipe(pServer, hSteamPipe);
        if (!pipe) return;
        // set client PID 
        pipe->m_clientPID = handshake.pid();

        LOG_IPC_DEBUG("Received handshake from {},{}", pipe->DebugString(), handshake.DebugString());
        PipeManager::OnHandshake(pipe);
    }

    HOOK_FUNC(IPCProcessMessage, bool,void* pServer, HSteamPipe hSteamPipe,
              CUtlBuffer* pRead, CUtlBuffer* pWrite)
    {
        // handle handshake messages
        HandleHandshake(pServer, hSteamPipe, pRead);

        IPCDispatch dispatch = ResolveDispatch(pServer, hSteamPipe, pRead);
        // If we didn't find a handler for this message, just pass through to the original function.
        if(!dispatch.enabled()) return oIPCProcessMessage(pServer, hSteamPipe, pRead, pWrite);

        // If we did find a handler, run the pre-handler
        if (dispatch.handler->pre)
            dispatch.handler->pre(dispatch.pipe, pRead, pWrite);

        // Then call the original function to let steamclient process the message as normal.
        bool result = oIPCProcessMessage(pServer, hSteamPipe, pRead, pWrite);

        // Ultimately the post-handler can choose to modify the response.
        if (result && dispatch.handler->post)
            dispatch.handler->post(dispatch.pipe, pRead, pWrite);

        return result;
    }

} // namespace


namespace Hooks_IPC {

    void Install() {
        RESOLVE_C(GetPipeClient);

        // Each module registers a static array. Hash lookup against the
        // IPCLoader metadata happens inside RegisterHandlers.
        Hooks_IPC_ISteamUser::Register();
        Hooks_IPC_ISteamUtils::Register();

        LOG_IPC_INFO("Hooks_IPC: {} handlers registered", g_Handlers.size());

        HOOK_BEGIN();
        INSTALL_HOOK_C(IPCProcessMessage);
        HOOK_END();
    }

    void Uninstall() {
        UNHOOK_BEGIN();
        UNINSTALL_HOOK_C(IPCProcessMessage);
        UNHOOK_END();
    }

    void RegisterHandlers(std::span<const IPCHandlerEntry> entries) {
        for (const auto& e : entries) {
            const auto* m = IPCLoader::Find(e.interfaceName, e.methodName);
            if (!m) {
                LOG_IPC_WARN("[Handler Disabled] no IPC spec for {}",e.DebugString());
                continue;
            }
            auto& handler = g_Handlers.emplace_back(e,*m);
            LOG_IPC_DEBUG("Hooks_IPC: resolved {}", handler.DebugString());
        }
    }

}
