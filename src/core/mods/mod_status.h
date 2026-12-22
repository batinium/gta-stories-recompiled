// [sa] "Does this mod work?": the ONE list of answers the launcher's Mods page and the game's mods menu show, their texts, the small
// file the game writes at every start (what each mod really did) and the rule that reads it back. Header-only standard C++, so the
// game (sa_modmgr_verdict.cpp, sa_mod_results.cpp) and the launcher (launcher/model/mods_native.cpp) share one copy;
// tools/mods.py has the same rules in Python (tools/mods_parity_check.py compares the two).
//
//   WORKS                everything that matters in the mod is used
//   PARTLY               it works, but something a player would miss is left out
//   NOT SUPPORTED        nothing in it can work here
//   SCRIPT ACCESS OFF    its script stopped because the player took the mod's script access away
//   REPLACED             other mods replace every file of it (load order, not a fault)
//   NOT TRIED YET        the game has not loaded it since it was installed or changed: nothing is known
//   NO GAME FILES        a readme or pictures, nothing for the game
//   OFF                  switched off
//
// The file: <mods folder>/modresults.ini, one section per mod, written by the game only (sa_mod_results.cpp), never inside a mod's
// folder; deleting it only makes the launcher say NOT TRIED YET until the next start. docs/MODS.md "Does it work? The chip".
#pragma once

#include "core/mods/mod_kinds.h"
#include "util/crc32.h"
#include "util/file_io.h"
#include "util/str.h"
#include "util/u8path.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>

#ifndef TR_NOOP
#define TR_NOOP(text) text // marks a text for tools/i18n.py (launcher/core/i18n.h and ui/gametext.h have the same line)
#endif

namespace core::modstatus
{
    enum class Chip
    {
        NotTried,
        Works,
        Partly,
        NotSupported,
        NeedsAccess,
        Replaced,
        NoFiles,
        Off
    };

    struct ChipText
    {
        Chip chip;
        const char *key;  // in modresults.ini and the launcher's JSON
        const char *text; // what the player reads, in both programs
    };
    inline const ChipText kChips[] = {
        {Chip::NotTried, "not_tried", TR_NOOP("NOT TRIED YET")},
        {Chip::Works, "works", TR_NOOP("WORKS")},
        {Chip::Partly, "partly", TR_NOOP("PARTLY")},
        {Chip::NotSupported, "not_supported", TR_NOOP("NOT SUPPORTED")},
        {Chip::NeedsAccess, "needs_access", TR_NOOP("SCRIPT ACCESS OFF")},
        {Chip::Replaced, "replaced", TR_NOOP("REPLACED")},
        {Chip::NoFiles, "no_files", TR_NOOP("NO GAME FILES")},
        {Chip::Off, "off", TR_NOOP("OFF")},
    };
    inline const char *chipText(Chip c)
    {
        for (const ChipText &t : kChips)
            if (t.chip == c)
                return t.text;
        return "";
    }
    inline const char *chipKey(Chip c)
    {
        for (const ChipText &t : kChips)
            if (t.chip == c)
                return t.key;
        return "";
    }
    inline Chip chipForKey(const std::string &key) // an unknown word (a newer game wrote it): nothing is known
    {
        for (const ChipText &t : kChips)
            if (key == t.key)
                return t.chip;
        return Chip::NotTried;
    }

    // Why, in one line: {0} a count of files or scripts, {1} a name (a file, a script, a mod).
    struct WhyText
    {
        const char *key;
        const char *text;
    };
    inline const WhyText kWhys[] = {
        {"all_used", TR_NOOP("The game uses everything that matters in it.")},
        {"few_left", TR_NOOP("It works. Files left out: {0}, for example {1}.")},
        {"plugin_left", TR_NOOP("It works. Its PC plug-in is left out: {1}.")},
        {"some_replaced", TR_NOOP("It works. Files that another mod replaces: {0} ({1}).")},
        {"settings_only", TR_NOOP("It works. It is only a settings page.")},
        {"files_left", TR_NOOP("It works in part. Files the game can't use: {0}, for example {1}.")},
        {"archive_left", TR_NOOP("It works in part. Its archive of the whole game's files is left out: {1}.")},
        {"scripts_some", TR_NOOP("It works in part. Scripts that stopped: {0}, for example {1}.")},
        {"script_late", TR_NOOP("Its script ran for a while and then stopped: {1}.")},
        {"script_error", TR_NOOP("A script of it has a mistake and does not run: {1}")},
        {"needs_mod", TR_NOOP("It needs another mod that is missing or off: {1}.")},
        {"plugin_only", TR_NOOP("There are only PC plug-ins in it. They can't run here.")},
        {"scripts_cannot", TR_NOOP("Its script needs the PC game and can't run here: {1}.")},
        {"no_match", TR_NOOP("None of its files fit this game. It is for a PC plug-in or another game.")},
        {"unknown_format", TR_NOOP("The game can't read this kind of file: {1}.")},
        {"packed", TR_NOOP("It is still packed: {1}. Unpack it and install what is inside.")},
        {"needs_access", TR_NOOP("You took its script access away, so its script stopped: {1}.")},
        {"all_replaced", TR_NOOP("Another mod replaces all its files: {1}. To use this one, let it load later.")},
        {"no_files", TR_NOOP("There is only a readme or pictures in it.")},
        {"first_start", TR_NOOP("The game has not loaded this mod yet. Start the game to see if it works.")},
        {"changed", TR_NOOP("Something changed since the last start. Start the game to see if it works.")},
        {"scripts_wait", TR_NOOP("Its scripts start when you play. Load a game to see if they work.")},
        {"on_request", TR_NOOP("Its scripts start when you pick them in the CLEO tab.")},
        {"off", TR_NOOP("This mod is switched off.")},
    };
    inline const char *reasonText(const std::string &key) // "" for an unknown key
    {
        for (const WhyText &t : kWhys)
            if (key == t.key)
                return t.text;
        return "";
    }

    struct Status
    {
        Chip chip = Chip::NotTried;
        std::string why = "first_start"; // a key of kWhys
        int n = 0;                       // {0}
        std::string name;                // {1}
        bool operator==(const Status &o) const { return chip == o.chip && why == o.why && n == o.n && name == o.name; }
    };

    // ---- has the mod changed since? ----

    // The files whose change can change the answer: what the game loads. Not readmes, pictures of a page, .ini and .sav files: scripts and
    // the mods menu write those themselves. `_unpacked_*` folders are the game's own copies of an archive's files.
    inline bool countsForChange(const std::string &relLower)
    {
        size_t at = 0;
        for (size_t slash; (slash = relLower.find('/', at)) != std::string::npos; at = slash + 1)
            if (relLower.compare(at, 10, "_unpacked_") == 0 || relLower[at] == '.')
                return false;
        const std::string leaf = relLower.substr(at);
        if (leaf.empty() || leaf[0] == '.')
            return false;
        if (leaf == "gtadat.txt" || leaf == "loader.txt")
            return true;
        const size_t dot = leaf.rfind('.');
        constexpr std::string_view kKinds = " .dff .txd .col .ifp .png .tga .dds .bmp .ide .ipl .dat .cfg .zon .wav .mp3 .ogg .fxt .gxt .sf .img .scm .lua"
                                            " .cs .cs3 .cs4 .csa .csi .cm .cleo .asi .dll .exe ";
        return dot != std::string::npos && (kKinds.find(" " + leaf.substr(dot) + " ") != std::string_view::npos || modkinds::isOfGame(leaf.substr(dot)));
    }

    // A file's time in whole seconds since 1970, exactly what Python's st_mtime_ns // 10**9 gives: the file clock and the system clock
    // differ by whole seconds on every platform, so the rounded difference is exact.
    inline int64_t unixSeconds(std::filesystem::file_time_type t)
    {
        using namespace std::chrono;
        static const int64_t offset = [] {
            const double sys = duration<double>(system_clock::now().time_since_epoch()).count();
            const double file = duration<double>(std::filesystem::file_time_type::clock::now().time_since_epoch()).count();
            return static_cast<int64_t>(std::llround(sys - file));
        }();
        return static_cast<int64_t>(floor<seconds>(t.time_since_epoch()).count()) + offset;
    }

    // Names, sizes and times of a mod's files in one short text; the order the files come in does not matter.
    class Print
    {
    public:
        void add(const std::string &rel, uint64_t size, int64_t seconds) // rel: UTF-8, '/' between folders
        {
            const std::string low = sa_util::lowerAscii(rel);
            if (!countsForChange(low))
                return;
            const std::string line = low + "|" + std::to_string(size) + "|" + std::to_string(seconds);
            m_sum += sa_util::crc32(reinterpret_cast<const uint8_t *>(line.data()), line.size());
            m_bytes += size;
            ++m_files;
        }
        std::string text() const
        {
            char b[64];
            std::snprintf(b, sizeof b, "%llx-%llx-%08lx", static_cast<unsigned long long>(m_files), static_cast<unsigned long long>(m_bytes),
                          static_cast<unsigned long>(m_sum & 0xFFFFFFFFu));
            return b;
        }

    private:
        uint64_t m_files = 0, m_bytes = 0, m_sum = 0;
    };
    inline std::string slashed(std::string path) // a Windows path with '/' between the folders
    {
        for (char &c : path)
            if (c == '\\')
                c = '/';
        return path;
    }
    inline std::string printOf(const std::filesystem::path &folder)
    {
        namespace fs = std::filesystem;
        Print p;
        std::error_code ec;
        for (fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
        {
            std::error_code e2;
            if (!it->is_regular_file(e2))
                continue;
            const uint64_t size = static_cast<uint64_t>(fs::file_size(it->path(), e2));
            const auto t = fs::last_write_time(it->path(), e2);
            if (!e2)
                p.add(slashed(sa_util::u8(it->path().lexically_relative(folder))), size, unixSeconds(t));
        }
        return p.text();
    }

    // ---- the file the game writes ----
    inline const char *kResultsFile = "modresults.ini";
    struct Record
    {
        Status status;
        std::string print;    // the mod's files at that start (Print)
        bool scripts = false; // it has CLEO scripts
        bool access = false;  // script access was on at that start
    };
    using Records = std::map<std::string, Record>; // by folder name, lower case (ASCII)

    inline Records parseRecords(const std::string &text)
    {
        Records out;
        Record *r = nullptr;
        std::istringstream in(text);
        std::string line;
        while (std::getline(in, line))
        {
            line = sa_util::trim(line);
            if (line.empty() || line[0] == ';')
                continue;
            if (line.front() == '[' && line.back() == ']')
            {
                r = &out[sa_util::lowerAscii(line.substr(1, line.size() - 2))];
                *r = Record();
                continue;
            }
            const size_t eq = line.find('=');
            if (!r || eq == std::string::npos)
                continue;
            const std::string k = line.substr(0, eq), v = line.substr(eq + 1);
            if (k == "chip")
                r->status.chip = chipForKey(v);
            else if (k == "why")
                r->status.why = v;
            else if (k == "n")
                r->status.n = std::atoi(v.c_str());
            else if (k == "name")
                r->status.name = v;
            else if (k == "files")
                r->print = v;
            else if (k == "scripts")
                r->scripts = v == "1";
            else if (k == "access")
                r->access = v == "1";
        }
        return out;
    }
    inline Records readRecords(const std::filesystem::path &modsRoot) { return parseRecords(sa_util::readFile(modsRoot / kResultsFile)); }
    inline std::string recordText(const std::string &folder, const Record &r)
    {
        std::string name = r.status.name;
        for (char &c : name)
            if (c == '\n' || c == '\r')
                c = ' ';
        return "[" + folder + "]\nchip=" + chipKey(r.status.chip) + "\nwhy=" + r.status.why + "\nn=" + std::to_string(r.status.n) + "\nname=" + name +
               "\nfiles=" + r.print + "\nscripts=" + (r.scripts ? "1" : "0") + "\naccess=" + (r.access ? "1" : "0") + "\n";
    }

    // ---- what to show ----

    // The mod as it is on the disk now; `modOn`: is the mod of this folder name there and switched on.
    struct Now
    {
        bool on = true;
        bool access = false; // script access is on
        std::string print;
    };
    // The game's own answer as far as it still holds; `known` false: there is none, or the mod, its permission or the mod it lost to
    // changed since, and `out` says so (NOT TRIED YET).
    template <class ModOn>
    bool fromRecord(const Record *r, const Now &now, const ModOn &modOn, Status &out)
    {
        if (!r || r->print.empty())
        {
            out = Status();
            return false;
        }
        const Status &s = r->status;
        const bool accessMatters = r->scripts && r->access != now.access && !(s.chip == Chip::Works && now.access);
        const bool otherMod = (s.why == "all_replaced" && !modOn(s.name)) || (s.why == "needs_mod" && modOn(s.name));
        if (r->print != now.print || accessMatters || otherMod)
        {
            out = Status{Chip::NotTried, "changed", 0, ""};
            return false;
        }
        out = s;
        return true;
    }

    // Before the game has loaded a mod: what its file names alone can say. NOT SUPPORTED only when nothing in it can be for the game.
    class Guess
    {
    public:
        void add(const std::string &leaf) // a file's name without its folders, lower case (ASCII)
        {
            const size_t dot = leaf.rfind('.');
            const std::string e = dot == std::string::npos ? "" : leaf.substr(dot);
            if (leaf.empty() || leaf[0] == '.' || sa_util::isOneOf(leaf, {"mod.ini", "mod.toml", "mod.json", "preview.png", "icon.png"}) || sa_util::startsWith(leaf, "readme"))
                return;
            if (sa_util::isOneOf(e, {".asi", ".dll", ".exe", ".cleo"}))
                ++m_plugins;
            else if (sa_util::isOneOf(e, {".zip", ".7z", ".rar"}))
                first(m_archive, leaf);
            else if (sa_util::isOneOf(e, {".ini", ".json"})) // settings: a plug-in's, a script's or a settings page's
                ++m_settings;
            else if (countsForChange(leaf))
                ++m_useful;
            else if (!sa_util::isOneOf(e, {"", ".txt", ".md", ".nfo", ".rtf", ".doc", ".docx", ".pdf", ".url", ".html", ".htm", ".jpg", ".jpeg", ".gif", ".ico", ".lnk", ".db", ".diz", ".log", ".sav", ".unpacked"}))
                first(m_unknown, leaf);
        }
        bool useful() const { return m_useful > 0; }
        Status status() const
        {
            if (m_useful)
                return Status();
            if (m_plugins)
                return {Chip::NotSupported, "plugin_only", 0, ""};
            if (!m_archive.empty())
                return {Chip::NotSupported, "packed", 0, m_archive};
            if (m_settings)
                return Status();
            if (!m_unknown.empty())
                return {Chip::NotSupported, "unknown_format", 0, m_unknown};
            return {Chip::NoFiles, "no_files", 0, ""};
        }

    private:
        // the same name whatever order the files are listed in
        static void first(std::string &have, const std::string &leaf)
        {
            if (have.empty() || leaf < have)
                have = leaf;
        }
        int m_useful = 0, m_plugins = 0, m_settings = 0;
        std::string m_archive, m_unknown;
    };

    // The script permissions. Every mod has all of them until the player takes them away for it: a "no_globals" in its
    // modmanager.ini [allow] line (tools/mods.py access_of, switch_script_access).
    inline constexpr const char *kPermissions = "cleo_globals,cleo_any,cleo_memory,native_any";
    inline bool accessRevoked(const std::string &allowLine) { return sa_util::contains(sa_util::lowerAscii(allowLine), "no_globals"); }
    // The [allow] line with the access given back or taken away; the other words of an older line stay
    inline std::string accessLine(const std::string &allowLine, bool on)
    {
        std::string out;
        for (const std::string &part : sa_util::splitParts(allowLine, ','))
            if (const std::string t = sa_util::trim(part); !t.empty() && sa_util::lowerAscii(t) != "no_globals")
                out += (out.empty() ? "" : ",") + t;
        return on ? out : out + (out.empty() ? "" : ",") + "no_globals";
    }

    // What the launcher shows: the record while it holds, else the guess. A guess that knows more than "not tried" (only PC plug-ins ...)
    // is said even for a mod that changed.
    template <class ModOn>
    Status shownStatus(const Record *r, const Now &now, const ModOn &modOn, const Guess &guess)
    {
        if (!now.on)
            return {Chip::Off, "off", 0, ""};
        Status s;
        if (fromRecord(r, now, modOn, s))
            return s;
        const Status g = guess.status();
        return g.chip == Chip::NotTried ? s : g;
    }
}
