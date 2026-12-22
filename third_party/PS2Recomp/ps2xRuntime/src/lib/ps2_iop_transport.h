#pragma once

#include "ps2_iop_host.h"
#include "ps2_runtime.h"
#include "runtime/ps2_iop_native.h"
#include "ps2x/iop/iop_subsystem.h"

#include <cstdlib>
#include <functional>
#include <utility>

class PS2IopTransport
{
public:
    [[nodiscard]] static ps2x::iop::RpcAbi selectRpcAbi(
        const PS2Runtime *runtime,
        const ps2x::iop::RpcAbiRequest &request)
    {
        return runtime
                   ? runtime->selectIopRpcAbi(request)
                   : ps2x::iop::RpcAbi::RuntimeDefault;
    }

    [[nodiscard]] static ps2x::iop::RpcResult handleRpc(
        PS2Runtime *runtime,
        uint8_t *rdram,
        R5900Context *context,
        ps2x::iop::RpcRequest request)
    {
        return runtime
                   ? runtime->handleIopRpc(rdram, context, std::move(request))
                   : ps2x::iop::RpcResult{};
    }

    // [sa] handleRpc on the IOP thread: returns at once, `done` runs on the game thread when the reply is in memory. False:
    // not possible (no IOP thread, a native server, PS2X_RPC_RECORD, PS2X_IOP_RPC_ASYNC=0), call handleRpc.
    [[nodiscard]] static bool startRpc(PS2Runtime *runtime, const ps2x::iop::RpcRequest &request,
                                       std::function<void(const ps2x::iop::RpcResult &)> done)
    {
        static const bool on = [] { const char *v = std::getenv("PS2X_IOP_RPC_ASYNC"); return !(v && v[0] == '0'); }();
        return runtime && on && !ps2_iop_native::recording() && !ps2_iop_native::hasServer(request.sid) &&
               ps2_iop_native::emulatedIop() && runtime->m_iopHost->startRpc(request, std::move(done));
    }

    // [sa] game thread: every RPC started is done when this returns
    static void finishRpcs(PS2Runtime *runtime)
    {
        if (runtime)
            runtime->m_iopHost->finishRpcs();
    }

    [[nodiscard]] static bool canBindRpc(const PS2Runtime *runtime, uint32_t sid)
    {
        return !runtime || runtime->canBindIopRpc(sid);
    }

    static void notifyTransfer(
        PS2Runtime *runtime,
        uint8_t *rdram,
        const ps2x::iop::SifTransfer &transfer)
    {
        if (runtime)
        {
            runtime->notifyIopSifTransfer(rdram, transfer);
        }
    }

    static void reset(PS2Runtime *runtime)
    {
        if (runtime)
        {
            runtime->resetIop();
        }
    }
};
