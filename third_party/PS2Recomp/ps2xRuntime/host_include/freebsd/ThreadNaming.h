// [sa] FreeBSD's ThreadNaming.h, found before include/ThreadNaming.h there (ps2xRuntime/CMakeLists.txt). The released header
// has no FreeBSD case, and its text is part of the game pack's interface id (tools/pack_abi_check.py), so it stays as it is.
#pragma once

#include <pthread.h>
#include <pthread_np.h>
#include <string_view>

namespace ThreadNaming
{
    inline void SetCurrentThreadName(std::string_view name) { pthread_set_name_np(pthread_self(), name.data()); }
}
