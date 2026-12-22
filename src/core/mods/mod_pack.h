// [sa] What the two mod lists (the launcher's Mods page, the game's F5 > Mods and Mod Bay) share about packs, the mods of one install
// (`pack=` in mod.ini): how a pack and its parts are called on the screen (folders are never renamed), and which parts stay off when
// the whole pack is switched on again. Header only, plain C++. tools/mods.py writes the same file (tools/mods_parity_check.py).
//
// A part's folder is "<set> - <part>" when several parts came from one folder of the pack ("Bonus - HQ VC Fire"): the set is shown once.
// The file <mods folder>/modpacks.ini: one section per pack (its key), one line per part that was off when the pack was last switched
// off, or that the installer left off. It is only read when the pack is switched on.
#pragma once

#include "util/file_io.h"
#include "util/str.h"

#include <cctype>
#include <filesystem>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace core::modpack
{
    // ---- names ----

    // the text without spaces at its ends and with one space where there are several
    inline std::string singleSpaces(const std::string &s)
    {
        std::string out;
        for (char c : sa_util::trim(s))
            if (c != ' ' || out.empty() || out.back() != ' ')
                out += c;
        return out;
    }
    // "Bonus - HQ VC Fire" -> "Bonus"; "" when the folder names no set
    inline std::string setOfFolder(const std::string &folder)
    {
        const size_t at = folder.find(" - ");
        return at == std::string::npos ? std::string() : sa_util::trim(folder.substr(0, at));
    }
    // a set as a heading: "RoSA Project Evolved v1.2" -> "RoSA Project Evolved"
    inline std::string setCaption(const std::string &set)
    {
        const size_t at = set.rfind(' ');
        if (at == std::string::npos || at == 0)
            return singleSpaces(set);
        size_t i = at + 1;
        if (i < set.size() && (set[i] == 'v' || set[i] == 'V'))
            ++i;
        bool version = i < set.size() && i > at + 1;
        for (; i < set.size() && version; ++i)
            version = std::isdigit(static_cast<unsigned char>(set[i])) || set[i] == '.';
        return singleSpaces(version ? set.substr(0, at) : set);
    }
    // a part's title below the heading of its set: "RoSA Project Evolved v1.2 - RoSA Project Evolved -  Exterior" -> "Exterior"
    inline std::string shortPartName(const std::string &title, const std::string &set)
    {
        std::string t = singleSpaces(title);
        for (const std::string &head : {singleSpaces(set), setCaption(set)})
            if (const std::string cut = head + " - "; !head.empty() && t.size() > cut.size() && sa_util::startsWith(sa_util::lowerAscii(t), sa_util::lowerAscii(cut)))
                t = sa_util::trim(t.substr(cut.size()));
        return t;
    }
    // The sets of a pack: lower-case set -> how many of its parts. Only a set of two or more is shown as one.
    struct Sets
    {
        std::map<std::string, int> parts;
        int total = 0;
        void add(const std::string &folder)
        {
            ++total;
            if (const std::string s = setOfFolder(folder); !s.empty())
                ++parts[sa_util::lowerAscii(s)];
        }
        // the set a part is shown under, "" when it stands alone in the pack
        std::string of(const std::string &folder) const
        {
            const std::string s = setOfFolder(folder);
            const auto it = parts.find(sa_util::lowerAscii(s));
            return it != parts.end() && it->second >= 2 ? s : std::string();
        }
        bool single() const { return parts.size() == 1 && parts.begin()->second == total && total >= 2; } // every part is of one set
    };
    // A pack's name on the screen. When all that is installed of it is one set (RoSA out of a bigger pack), that set's name: the pack
    // it came out of would name mods that are not there.
    inline std::string shownPackName(const std::string &pack, const std::string &firstFolder, const Sets &sets)
    {
        const std::string set = setCaption(setOfFolder(firstFolder));
        const bool named = sa_util::lowerAscii(pack).find(sa_util::lowerAscii(set)) != std::string::npos; // the pack is called after it
        return sets.single() && !named ? set : sa_util::trim(pack);
    }

    // ---- which parts stay off ----

    struct PartState
    {
        std::string folder, pack; // pack: its key (core::modmeta::packKey), "" none
        bool on = false;
    };
    using LeftOff = std::map<std::string, std::set<std::string>>; // pack key -> folders, lower case

    inline const char *kLeftOffFile = "modpacks.ini";

    inline LeftOff parseLeftOff(const std::string &text)
    {
        LeftOff out;
        std::set<std::string> *now = nullptr;
        std::istringstream in(text);
        std::string line;
        while (std::getline(in, line))
        {
            line = sa_util::trim(line);
            if (line.empty() || line[0] == ';')
                continue;
            if (line.front() == '[' && line.back() == ']')
                now = &out[sa_util::lowerAscii(line.substr(1, line.size() - 2))];
            else if (now)
                now->insert(sa_util::lowerAscii(line));
        }
        return out;
    }
    inline std::string leftOffText(const LeftOff &l)
    {
        std::string out = "; parts of a mod pack that stay off when the whole pack is switched on again\n";
        for (const auto &[pack, folders] : l)
        {
            out += "[" + pack + "]\n";
            for (const std::string &f : folders)
                out += f + "\n";
        }
        return out;
    }
    inline LeftOff readLeftOff(const std::filesystem::path &modsRoot) { return parseLeftOff(sa_util::readFile(modsRoot / kLeftOffFile)); }
    inline bool writeLeftOff(const std::filesystem::path &modsRoot, const LeftOff &l) { return sa_util::writeFileAtomic(modsRoot / kLeftOffFile, leftOffText(l)); }

    inline bool staysOff(const LeftOff &l, const std::string &pack, const std::string &folder)
    {
        const auto it = l.find(pack);
        return it != l.end() && it->second.count(sa_util::lowerAscii(folder)) > 0;
    }
    // The mods `named` are about to be switched off together, `all` is how they are now: every pack that is then off as a whole remembers
    // which of its parts were off already. One switch of one mod is not a pack's: nothing is remembered. True: `l` changed.
    inline bool rememberLeftOff(LeftOff &l, const std::vector<PartState> &all, const std::vector<std::string> &named)
    {
        std::set<std::string> off;
        for (const std::string &n : named)
            off.insert(sa_util::lowerAscii(n));
        std::map<std::string, std::vector<const PartState *>> packs;
        for (const PartState &p : all)
            if (!p.pack.empty())
                packs[p.pack].push_back(&p);
        bool changed = false;
        for (const auto &[key, parts] : packs)
        {
            int on = 0, hit = 0, stay = 0;
            for (const PartState *p : parts)
            {
                const bool n = off.count(sa_util::lowerAscii(p->folder)) > 0;
                on += p->on;
                hit += n;
                stay += p->on && !n;
            }
            if (!on || stay || hit < 2)
                continue;
            std::set<std::string> &keep = l[key];
            keep.clear();
            for (const PartState *p : parts)
                if (!p->on)
                    keep.insert(sa_util::lowerAscii(p->folder));
            changed = true;
        }
        return changed;
    }
}
