// The running executable's path on Linux and FreeBSD ("" when it can't be read). Header-only: the game and the
// launcher include it.
#pragma once

#include <string>

#if defined(__FreeBSD__)
#include <sys/types.h>
#include <sys/sysctl.h>
#else
#include <unistd.h>
#endif

namespace sa_util
{
    inline std::string selfExePath()
    {
        char buf[4096];
#if defined(__FreeBSD__)
        const int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PATHNAME, -1}; // no /proc by default
        size_t n = sizeof(buf);
        if (sysctl(mib, 4, buf, &n, nullptr, 0) == 0 && n > 1)
            return std::string(buf, n - 1); // n counts the NUL
#else
        const ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf));
        if (n > 0 && static_cast<size_t>(n) < sizeof(buf))
            return std::string(buf, static_cast<size_t>(n));
#endif
        return {};
    }
}
