// Stories' environment switches are VCS_<NAME>; the shared code (third_party/PS2Recomp, src/) reads SA_<NAME>. Each VCS_ variable is
// therefore also given under its SA_ name: all of them once at the start of main, and any set later by set(). VCS_ wins over an
// SA_ variable of the same name. The PS2X_ switches have one name everywhere.
#pragma once

#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <stdlib.h> // _environ
#else
extern "C" char **environ;
#endif

namespace vcs::env_alias
{
    inline void put(const char *name, const char *value)
    {
#if defined(_WIN32)
        _putenv_s(name, value);
#else
        setenv(name, value, 1);
#endif
    }

    // sets `name`, and its SA_ name when it is a VCS_ one
    inline void set(const char *name, const char *value)
    {
        put(name, value);
        if (std::strncmp(name, "VCS_", 4) == 0)
            put((std::string("SA_") + (name + 4)).c_str(), value);
    }

    // every VCS_ variable of the environment under its SA_ name; first thing in main, before anything reads one
    inline void applyAll()
    {
        std::vector<std::string> found; // the names, copied: setenv may move the list
#if defined(_WIN32)
        char **list = _environ;
#else
        char **list = environ;
#endif
        for (; list && *list; ++list)
            if (std::strncmp(*list, "VCS_", 4) == 0)
                found.push_back(std::string(*list, std::strcspn(*list, "=")));
        for (const std::string &name : found)
            if (const char *value = std::getenv(name.c_str())) // not the list's text: the one-process host's own value comes first
                put(("SA_" + name.substr(4)).c_str(), std::string(value).c_str());
    }
}
