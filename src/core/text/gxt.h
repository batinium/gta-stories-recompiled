// [sa] The GXT text table (version 4): the container, the PC version's button tokens, and a PC table made fit for the console.
//
// The PC game's table has the console's layout, key hash and character set, with two differences (docs/SETTINGS.md "Game
// language"): a button is written ~k~~PED_SPRINT~ (an action, looked up in the key bindings) where the console writes ~x~,
// and the texts only the console needs (memory card, controller) are not in it. Header-only standard C++.
#pragma once

#include "util/str.h" // upper

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace core::gxt
{
    // PC control tokens ~k~~PED_SPRINT~ -> the console's ~x~ (the pairs the PC and PS2 texts of the same line give)
    inline const char *padToken(const std::string &n)
    {
        static const std::map<std::string, const char *> m = {
            {"CONVERSATION_NO", "~<~"}, {"CONVERSATION_YES", "~>~"}, {"GO_LEFT", "~<~"}, {"GO_RIGHT", "~>~"}, {"GO_FORWARD", "~u~"},
            {"GO_BACK", "~d~"}, {"GROUP_CONTROL_BWD", "~d~"}, {"GROUP_CONTROL_FWD", "~u~"}, {"PED_ANSWER_PHONE", "~K~"},
            {"PED_CYCLE_WEAPON_LEFT", "~M~"}, {"PED_CYCLE_WEAPON_RIGHT", "~V~"}, {"PED_DUCK", "~A~"}, {"PED_FIREWEAPON", "~o~"},
            {"PED_JUMPING", "~q~"}, {"PED_LOCK_TARGET", "~J~"}, {"PED_LOOKBEHIND", "~C~"}, {"PED_SNIPER_ZOOM_IN", "~M~"},
            {"PED_SNIPER_ZOOM_OUT", "~V~"}, {"PED_SPRINT", "~x~"}, {"TOGGLE_SUBMISSIONS", "~C~"}, {"VEHICLE_ACCELERATE", "~x~"},
            {"VEHICLE_BRAKE", "~q~"}, {"VEHICLE_ENTER_EXIT", "~t~"}, {"VEHICLE_FIREWEAPON_ALT", "~K~"}, {"VEHICLE_HANDBRAKE", "~J~"},
            {"VEHICLE_HORN", "~A~"}, {"VEHICLE_LOOKLEFT", "~M~"}, {"VEHICLE_LOOKRIGHT", "~V~"}, {"VEHICLE_STEERLEFT", "~<~"},
            {"VEHICLE_STEERRIGHT", "~>~"}, {"VEHICLE_STEERUP", "~u~"}, {"VEHICLE_STEERDOWN", "~d~"}, {"VEHICLE_TURRETUP", "~u~"},
            {"VEHICLE_TURRETDOWN", "~d~"}, {"VEHICLE_TURRETLEFT", "~<~"}, {"VEHICLE_TURRETRIGHT", "~>~"},
            {"VEHICLE_RADIO_STATION_UP", "~u~"}, {"VEHICLE_RADIO_STATION_DOWN", "~d~"}, {"PED_CENTER_CAMERA_BEHIND_PLAYER", "~K~"},
            {"CAMERA_CHANGE_VIEW_ALL_SITUATIONS", "~h~SELECT~w~"}}; // (the console's text writes this button as a word)
        auto it = m.find(n);
        return it == m.end() ? nullptr : it->second;
    }
    // the button a console token draws ("~X~" and "~x~" are the same one), 0 = a colour or another token
    inline char buttonOf(char c)
    {
        switch (c)
        {
        case 'X': case 'T': case 'O': case 'Q': case 'U': case 'D': return static_cast<char>(c - 'A' + 'a');
        case 'x': case 't': case 'o': case 'q': case 'u': case 'd':
        case 'K': case 'J': case 'M': case 'V': case 'A': case 'C': case '<': case '>': return c;
        default: return 0;
        }
    }

    // the buttons of a console text, in order
    inline std::vector<char> buttonsIn(const std::string &s)
    {
        std::vector<char> out;
        for (size_t i = 0; i + 2 < s.size(); ++i)
            if (s[i] == '~')
            {
                const size_t e = s.find('~', i + 1);
                if (e == std::string::npos)
                    break;
                if (e == i + 2 && buttonOf(s[i + 1]))
                    out.push_back(buttonOf(s[i + 1]));
                i = e;
            }
        return out;
    }

    // `console`: the console's own text of the same line (any language), or null. One PC action is not one console button (the
    // minigame and vehicle texts name other ones), so that line decides: an action whose usual button is in it keeps that, and
    // those left over take the buttons left over, in order, when there are as many. Everything else gets the usual button.
    inline std::string convertTokens(const std::string &s, int &mapped, int &generic, const std::string *console = nullptr)
    {
        if (s.find("~k~~") == std::string::npos)
            return s;
        struct Token
        {
            size_t at, end;
            std::string name, text;
            bool settled = false;
        };
        std::vector<Token> tokens;
        for (size_t i = s.find("~k~~"); i != std::string::npos; i = s.find("~k~~", i))
        {
            const size_t e = s.find('~', i + 4);
            bool ok = e != std::string::npos && e > i + 4 && e - (i + 4) <= 40;
            for (size_t k = i + 4; ok && k < e; ++k)
                ok = std::isupper(static_cast<unsigned char>(s[k])) || std::isdigit(static_cast<unsigned char>(s[k])) || s[k] == '_';
            if (ok)
            {
                Token t{i, e + 1, s.substr(i + 4, e - i - 4), {}};
                if (const char *usual = padToken(t.name))
                    t.text = usual;
                tokens.push_back(t);
            }
            i = ok ? e + 1 : i + 4;
        }
        if (console)
        {
            std::vector<char> left = buttonsIn(*console);
            size_t open = tokens.size();
            for (Token &t : tokens)
                if (const auto it = t.text.size() == 3 ? std::find(left.begin(), left.end(), t.text[1]) : left.end(); it != left.end())
                {
                    left.erase(it);
                    t.settled = true;
                    --open;
                }
            if (open == left.size())
                for (Token &t : tokens)
                    if (!t.settled)
                    {
                        t.text = std::string("~") + left.front() + "~";
                        left.erase(left.begin());
                    }
        }
        std::string o;
        size_t from = 0;
        for (Token &t : tokens)
        {
            if (t.text.empty()) // no such button on a pad: "(sneak about)"
            {
                for (char &c : t.name)
                    c = c == '_' ? ' ' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                t.text = "(" + t.name + ")";
                ++generic;
            }
            else
                ++mapped;
            o += s.substr(from, t.at - from) + t.text;
            from = t.end;
        }
        return o + s.substr(from);
    }

    struct RawTable
    {
        std::string name;
        std::vector<std::pair<uint32_t, std::string>> e; // hash, bytes as stored (8-bit) or UTF-8-ish code units (16-bit: u16 pairs)
    };
    struct RawGxt
    {
        int bits = 8, version = 0;
        std::vector<RawTable> tables;
    };
    template <class T>
    T fileWord(const std::string &d, size_t o)
    {
        T v = 0;
        std::memcpy(&v, d.data() + o, sizeof v);
        return v;
    }

    inline bool readGxt(const std::string &d, RawGxt &g, std::string &err)
    {
        if (d.size() < 16)
            return err = "too short for a GXT", false;
        g.version = fileWord<uint16_t>(d, 0);
        g.bits = fileWord<uint16_t>(d, 2);
        if (d.compare(4, 4, "TABL") != 0)
            return err = "GXT version " + std::to_string(g.version) + " without a TABL chunk (an older game's GXT or not a GXT)", false;
        if (g.version != 4 || (g.bits != 8 && g.bits != 16))
            return err = "GXT version " + std::to_string(g.version) + " / " + std::to_string(g.bits) + " bit is not the San Andreas layout (version 4, 8 or 16 bit)", false;
        const uint32_t tsz = fileWord<uint32_t>(d, 8);
        if (tsz % 12 || tsz / 12 > 2048 || 12ull + tsz > d.size())
            return err = "damaged TABL chunk", false;
        for (uint32_t i = 0; i < tsz / 12; ++i)
        {
            char nm[9] = {};
            std::memcpy(nm, d.data() + 12 + i * 12, 8);
            size_t p = fileWord<uint32_t>(d, 12 + i * 12 + 8);
            RawTable t;
            t.name = sa_util::upper(nm);
            if (p + 8 > d.size())
                return err = "table " + t.name + " lies outside the file", false;
            if (d.compare(p, 4, "TKEY") != 0)
                p += 8; // a mission table starts with its name
            if (p + 8 > d.size() || d.compare(p, 4, "TKEY") != 0)
                return err = "table " + t.name + ": no TKEY chunk", false;
            const uint32_t ks = fileWord<uint32_t>(d, p + 4);
            const size_t keys = p + 8, tdat = keys + ks;
            if (ks % 8 || tdat + 8 > d.size() || d.compare(tdat, 4, "TDAT") != 0)
                return err = "table " + t.name + ": damaged TKEY / TDAT chunks", false;
            const uint32_t ds = fileWord<uint32_t>(d, tdat + 4);
            const size_t data = tdat + 8;
            if (data + ds > d.size())
                return err = "table " + t.name + ": TDAT outside the file", false;
            const size_t unit = g.bits / 8;
            for (uint32_t k = 0; k < ks / 8; ++k)
            {
                const uint32_t off = fileWord<uint32_t>(d, keys + k * 8), hash = fileWord<uint32_t>(d, keys + k * 8 + 4);
                if (off >= ds)
                    continue;
                size_t e = data + off;
                while (e + unit <= data + ds && (unit == 1 ? d[e] != 0 : (d[e] || d[e + 1])))
                    e += unit;
                t.e.emplace_back(hash, d.substr(data + off, e - (data + off)));
            }
            g.tables.push_back(std::move(t));
        }
        return true;
    }

    // a table of the PC version: only that one names its buttons by action
    inline bool fromPc(const std::string &bytes) { return bytes.find("~k~~") != std::string::npos; }

    struct PcStats
    {
        int mapped = 0, generic = 0; // button tokens turned into console buttons / written as "(sneak about)"
        int filled = 0;              // texts the PC table lacks, taken from `fallback`
    };

    // An 8-bit GXT file from its tables: the keys of each sorted by hash (the game searches them by halves), MAIN without its
    // name in front, the others with it, each table on a multiple of 4.
    inline std::string writeGxt(const RawGxt &g)
    {
        auto put = [](std::string &o, uint32_t v) { o.append(reinterpret_cast<const char *>(&v), 4); };
        std::string head, body;
        const size_t start = 12 + g.tables.size() * 12;
        for (size_t i = 0; i < g.tables.size(); ++i)
        {
            RawTable t = g.tables[i];
            std::stable_sort(t.e.begin(), t.e.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
            body.resize((body.size() + 3) & ~size_t{3});
            char name[8] = {};
            std::memcpy(name, t.name.data(), std::min<size_t>(t.name.size(), 8));
            head.append(name, 8);
            put(head, static_cast<uint32_t>(start + body.size()));
            if (i != 0)
                body.append(name, 8);
            std::string keys, data;
            for (const auto &[hash, text] : t.e)
            {
                put(keys, static_cast<uint32_t>(data.size()));
                put(keys, hash);
                data += text;
                data += '\0';
            }
            body += "TKEY";
            put(body, static_cast<uint32_t>(keys.size()));
            body += keys + "TDAT";
            put(body, static_cast<uint32_t>(data.size()));
            body += data;
        }
        std::string out("\x04\x00\x08\x00TABL", 8);
        put(out, static_cast<uint32_t>(head.size()));
        return out + head + body;
    }

    // A PC table as the console reads it: its button tokens become console buttons (the ones `fallback` names in the same
    // line, where it does), and a text it lacks comes from `fallback` (the disc's own table, English; "" = none). false = damaged, or not an 8-bit table: `out` is left alone.
    inline bool pcToConsole(const std::string &pc, const std::string &fallback, std::string &out, PcStats &st, std::string &err)
    {
        RawGxt g, base;
        if (!readGxt(pc, g, err))
            return false;
        if (g.bits != 8)
            return err = "a 16-bit table", false;
        std::string ignored;
        if (!fallback.empty() && (!readGxt(fallback, base, ignored) || base.bits != 8))
            base.tables.clear();
        for (RawTable &t : g.tables)
        {
            std::unordered_set<uint32_t> have;
            std::unordered_map<uint32_t, const std::string *> console;
            for (const RawTable &b : base.tables)
                if (b.name == t.name)
                    for (const auto &e : b.e)
                        console.emplace(e.first, &e.second);
            for (auto &[hash, text] : t.e)
            {
                const auto c = console.find(hash);
                text = convertTokens(text, st.mapped, st.generic, c == console.end() ? nullptr : c->second);
                have.insert(hash);
            }
            for (const RawTable &b : base.tables)
                if (b.name == t.name)
                    for (const auto &e : b.e)
                        if (have.insert(e.first).second)
                        {
                            t.e.push_back(e);
                            ++st.filled;
                        }
        }
        out = writeGxt(g);
        return true;
    }
}
