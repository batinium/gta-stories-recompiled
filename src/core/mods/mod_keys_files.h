// [sa] The walk over a mod's folder for the keys it uses, and how a key is named: the game's Mod keys page (sa_modkeys.cpp)
// and the launcher's mod settings (launcher/screens/mod_keys.cpp) read the same files the same way, so a key changed in one is the
// key the other means. Plain C++, nothing executed.
#pragma once

#include "core/mods/mod_keys_scan.h"
#include "platform/key_name.h"
#include "util/file_io.h"
#include "util/str.h"
#include "util/u8path.h"

#include <filesystem>
#include <functional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace core::modkeys
{
    // a key name as platform::keyName spells it (any case), plus the short words people write in ini files
    inline int keyFromName(const std::string &name)
    {
        static const std::unordered_map<std::string, int> names = [] {
            std::unordered_map<std::string, int> m;
            char buffer[16];
            for (int k = 1; k < platform::KEY_COUNT; ++k)
            {
                const std::string n = std::string(platform::keyNameOf(k, buffer));
                if (n != "?" && !m.count(sa_util::lower(n)))
                    m[sa_util::lower(n)] = k;
            }
            for (int d = 0; d <= 9; ++d) // "Num 4", "Numpad 4", "NUMPAD4" (the VK_ names)
                for (const char *p : {"num ", "numpad ", "numpad", "num"})
                    m[p + std::to_string(d)] = platform::KEY_KP_0 + d;
            const std::pair<const char *, int> extra[] = {{"shift", platform::KEY_LEFT_SHIFT}, {"control", platform::KEY_LEFT_CONTROL},
                    {"menu", platform::KEY_LEFT_ALT}, {"return", platform::KEY_ENTER},
                    {"esc", platform::KEY_ESCAPE}, {"back", platform::KEY_BACKSPACE},
                    {"lbutton", platform::KEY_MOUSE_LEFT}, {"rbutton", platform::KEY_MOUSE_RIGHT},
                    {"mbutton", platform::KEY_MOUSE_MIDDLE}, {"prior", platform::KEY_PAGE_UP},
                    {"next", platform::KEY_PAGE_DOWN}, {"capital", platform::KEY_CAPS_LOCK}};
            for (const auto &[n, k] : extra)
                m.emplace(n, k);
            return m;
        }();
        const auto it = names.find(sa_util::lower(sa_util::trim(name)));
        return it == names.end() ? 0 : it->second;
    }

    // either side of a modifier is the same key here (a script's 0x10 Shift reads both)
    inline int sameKey(int k)
    {
        switch (k)
        {
            case platform::KEY_RIGHT_SHIFT: return platform::KEY_LEFT_SHIFT;
            case platform::KEY_RIGHT_CONTROL: return platform::KEY_LEFT_CONTROL;
            case platform::KEY_RIGHT_ALT: return platform::KEY_LEFT_ALT;
            case platform::KEY_KP_ENTER: return platform::KEY_ENTER;
            default: return k;
        }
    }

    // every script and ini of the mod: its path in the mod's folder ('/' separators) and the keys found in it
    inline void forEachKeyFile(const std::filesystem::path &dir,
                               const std::function<void(const std::string &rel, bool ini, bool script, const std::vector<Hit> &hits)> &each)
    {
        std::error_code ec;
        size_t walked = 0;
        for (std::filesystem::recursive_directory_iterator it(dir, std::filesystem::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec))
        {
            if (++walked > 50000)
                break;
            if (!it->is_regular_file(ec))
                continue;
            const std::string e = sa_util::lower(sa_util::u8(it->path().extension()));
            const bool cleo = e == ".cs" || e == ".csa" || e == ".cs3" || e == ".cs4" || e == ".csi" || e == ".cm", lua = e == ".lua", ini = e == ".ini";
            if (!cleo && !lua && !ini)
                continue;
            const std::string rel = sa_util::u8Generic(std::filesystem::relative(it->path(), dir, ec));
            const std::string lrel = sa_util::lower(rel);
            if (lrel.rfind("save/", 0) == 0 || lrel.rfind("_disabled/", 0) == 0 || lrel == "mod.ini" || lrel == "modmanager.ini")
                continue;
            const uintmax_t size = it->file_size(ec);
            if (ec || size > (ini ? 256u * 1024u : 4u * 1024u * 1024u))
                continue;
            const std::string bytes = sa_util::readFile(it->path());
            each(rel, ini, cleo || lua, cleo ? scanCleo(bytes) : lua ? scanLua(bytes, keyFromName) : scanIni(bytes, keyFromName));
        }
    }
}
