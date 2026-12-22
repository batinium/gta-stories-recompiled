// See core/mods/mod_keymap_core.h.
#include "core/mods/mod_keymap_core.h"

#include "util/kv.h"
#include "util/str.h"

#include <algorithm>
#include <cctype>
#include <functional>
#include <sstream>

namespace core::modkeymap
{
    using sa_util::lower;

    const char *kindToken(Kind k)
    {
        switch (k)
        {
        case Kind::Key: return "k";
        case Kind::Word: return "w";
        case Kind::Lua: return "l";
        }
        return "k";
    }

    namespace
    {
        bool kindFrom(const std::string &t, Kind &k)
        {
            if (t == "k")
                k = Kind::Key;
            else if (t == "w")
                k = Kind::Word;
            else if (t == "l")
                k = Kind::Lua;
            else
                return false;
            return true;
        }
        std::vector<std::string> linesOfText(const std::string &text)
        {
            std::vector<std::string> v;
            size_t at = 0;
            while (at < text.size())
            {
                size_t e = text.find('\n', at);
                if (e == std::string::npos)
                    e = text.size();
                std::string l = text.substr(at, e - at);
                if (!l.empty() && l.back() == '\r')
                    l.pop_back();
                v.push_back(std::move(l));
                at = e + 1;
            }
            return v;
        }
        std::string joinLines(const std::vector<std::string> &v)
        {
            std::string s;
            for (const std::string &l : v)
                s += l + "\n";
            return s;
        }
        std::string ruleKey(const Rule &r)
        {
            return "modkey." + encodePart(r.mod) + "|" + encodePart(r.file) + "|" + kindToken(r.kind) + "|" + encodePart(r.ask) + ".t";
        }
        // the key of a line ("" when it has none), trimmed
        std::string keyOfLine(const std::string &line)
        {
            std::string k, v;
            const std::string t = sa_util::trim(line);
            if (t.empty() || t[0] == '#' || t[0] == ';' || !sa_util::splitLine(t, k, v))
                return {};
            return k;
        }
        bool targetOk(const std::string &t)
        {
            if (t.empty() || t.size() > 60)
                return false;
            for (unsigned char c : t)
                if (c < 0x20 || c == 0x7F)
                    return false;
            return true;
        }
        std::string setLine(const std::string &text, const std::string &key, const std::string &value)
        {
            std::vector<std::string> v = linesOfText(text);
            bool done = false;
            for (std::string &l : v)
                if (keyOfLine(l) == key)
                {
                    if (!done)
                        l = key + " = " + value;
                    done = true;
                }
            if (!done)
                v.push_back(key + " = " + value);
            return joinLines(v);
        }
        std::string dropLines(const std::string &text, const std::function<bool(const std::string &)> &drop)
        {
            std::vector<std::string> v = linesOfText(text), out;
            for (std::string &l : v)
            {
                const std::string k = keyOfLine(l);
                if (!k.empty() && drop(k))
                    continue;
                out.push_back(std::move(l));
            }
            return joinLines(out);
        }
    } // namespace

    std::string encodePart(const std::string &s)
    {
        static const char *hex = "0123456789ABCDEF";
        std::string o;
        for (size_t i = 0; i < s.size(); ++i)
        {
            const unsigned char c = static_cast<unsigned char>(s[i]);
            const bool edge = (i == 0 || i + 1 == s.size()) && (c == ' ' || c == '\t');
            if (c < 0x20 || c == 0x7F || c == '%' || c == '|' || c == '=' || c == ';' || c == '#' || c == '.' || edge)
                o += '%', o += hex[c >> 4], o += hex[c & 15];
            else
                o += static_cast<char>(c);
        }
        return o;
    }
    bool decodePart(const std::string &s, std::string &out)
    {
        out.clear();
        for (size_t i = 0; i < s.size(); ++i)
        {
            if (s[i] != '%')
            {
                out += s[i];
                continue;
            }
            auto h = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
            if (i + 2 >= s.size())
                return false;
            const int a = h(s[i + 1]), b = h(s[i + 2]);
            if (a < 0 || b < 0)
                return false;
            out += static_cast<char>(a * 16 + b);
            i += 2;
        }
        return true;
    }

    Doc readKeyDoc(const std::string &text)
    {
        Doc d;
        for (const std::string &raw : linesOfText(text))
        {
            const std::string line = sa_util::trim(raw);
            if (line.empty() || line[0] == '#' || line[0] == ';')
                continue;
            std::string k, v;
            if (!sa_util::splitLine(line, k, v))
                continue;
            if (sa_util::startsWith(k, "modkey."))
            {
                Rule r;
                bool ok = sa_util::endsWith(k, ".t") && k.size() > 9;
                if (ok)
                {
                    const std::vector<std::string> p = sa_util::splitParts(k.substr(7, k.size() - 9), '|');
                    ok = p.size() == 4 && decodePart(p[0], r.mod) && decodePart(p[1], r.file) && kindFrom(p[2], r.kind) && decodePart(p[3], r.ask) && !r.mod.empty() &&
                         !r.ask.empty() && targetOk(v);
                }
                if (!ok)
                {
                    ++d.damaged;
                    continue;
                }
                r.target = v;
                auto same = std::find(d.rules.begin(), d.rules.end(), r);
                if (same != d.rules.end())
                    same->target = v; // a later line wins
                else
                    d.rules.push_back(std::move(r));
            }
            else if (sa_util::startsWith(k, "notified."))
            {
                std::string mod;
                if (!decodePart(k.substr(9), mod) || mod.empty())
                    ++d.damaged;
                else if (sa_util::truthy(v) && std::find(d.notified.begin(), d.notified.end(), mod) == d.notified.end())
                    d.notified.push_back(mod);
            }
            else if (k == "seeded")
                d.seeded = sa_util::truthy(v);
        }
        return d;
    }

    std::string withRule(const std::string &text, const Rule &r, bool *ok)
    {
        if (ok)
            *ok = false;
        if (r.mod.empty() || r.ask.empty() || !targetOk(r.target))
            return text;
        if (ok)
            *ok = true;
        return setLine(text, ruleKey(r), r.target);
    }
    std::string withoutRule(const std::string &text, const Rule &r)
    {
        const std::string key = ruleKey(r);
        return dropLines(text, [&](const std::string &k) { return k == key; });
    }
    std::string withoutMod(const std::string &text, const std::string &mod)
    {
        const std::string head = "modkey." + encodePart(mod) + "|";
        return dropLines(text, [&](const std::string &k) { return sa_util::startsWith(k, head); });
    }
    std::string withNotified(const std::string &text, const std::string &mod) { return setLine(text, "notified." + encodePart(mod), "1"); }
    std::string withSeeded(const std::string &text) { return setLine(text, "seeded", "1"); }

    const Rule *findRule(const Doc &d, const std::string &mod, const std::string &file, Kind kind, const std::string &ask)
    {
        for (const Rule &r : d.rules)
            if (r.kind == kind && r.mod == mod && r.file == file && r.ask == ask)
                return &r;
        return nullptr;
    }
    bool wasNotified(const Doc &d, const std::string &mod)
    {
        for (const std::string &n : d.notified)
            if (n == mod)
                return true;
        return false;
    }
    int countFor(const Doc &d, const std::string &mod)
    {
        int n = 0;
        for (const Rule &r : d.rules)
            n += r.mod == mod ? 1 : 0;
        return n;
    }

    // ---- targets ----
    bool isPadTarget(const std::string &t) { return sa_util::startsWith(t, "pad:"); }
    const std::vector<std::string> &padButtonNames()
    {
        static const std::vector<std::string> n = {"up", "down", "left", "right", "cross", "circle", "square", "triangle", "l1", "r1", "start", "select", "l3", "r3"};
        return n;
    }
    std::vector<std::string> padButtons(const std::string &target)
    {
        std::vector<std::string> out;
        if (!isPadTarget(target))
            return out;
        const std::vector<std::string> given = sa_util::splitParts(lower(target.substr(4)), '+');
        for (const std::string &n : padButtonNames())
            if (std::find(given.begin(), given.end(), n) != given.end())
                out.push_back(n);
        return out;
    }
    std::string padTarget(const std::vector<std::string> &buttons)
    {
        std::vector<std::string> out;
        for (const std::string &n : padButtonNames())
            for (const std::string &b : buttons)
                if (lower(b) == n)
                {
                    out.push_back(n);
                    break;
                }
        return out.empty() ? std::string() : "pad:" + sa_util::join(out, "+");
    }
    std::string targetLabel(const std::string &target)
    {
        if (!isPadTarget(target))
            return target;
        std::string s;
        for (std::string b : padButtons(target))
        {
            for (char &c : b)
                c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            if (b.size() > 2 || b == "UP") // "CROSS" -> "Cross"; L1, R3 stay
                for (size_t i = 1; i < b.size(); ++i)
                    b[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(b[i])));
            s += (s.empty() ? "" : " + ") + b;
        }
        return s.empty() ? target : s;
    }

    // ---- the capture ----
    KeyCapture::Step KeyCapture::frame(const std::vector<int> &pressedKeys, int escapeKey, uint32_t padHeld, bool anyKeyHeld)
    {
        if (!armed)
        {
            armed = !anyKeyHeld && padHeld == 0;
            return Step::Waiting;
        }
        if (!pressedKeys.empty())
        {
            key = pressedKeys.front();
            return key == escapeKey ? Step::Cancelled : Step::Key;
        }
        pad |= padHeld;
        if (padHeld != 0 || pad == 0)
            return Step::Waiting;
        std::vector<std::string> names;
        for (size_t i = 0; i < padButtonNames().size(); ++i)
            if (pad >> i & 1u)
                names.push_back(padButtonNames()[i]);
        pad = 0;
        target = padTarget(names);
        return target.empty() ? Step::Waiting : Step::Pad;
    }

    // ---- mentions ----
    std::string mentionIn(const std::string &text, const std::string &keyName)
    {
        if (keyName.empty())
            return {};
        const std::string key = lower(keyName);
        const bool one = key.size() == 1;
        auto word = [](unsigned char c) { return std::isalnum(c) != 0; };
        for (const std::string &raw : linesOfText(text))
        {
            const std::string l = lower(raw);
            for (size_t at = l.find(key); at != std::string::npos; at = l.find(key, at + 1))
            {
                const size_t end = at + key.size();
                if ((at > 0 && word(static_cast<unsigned char>(l[at - 1]))) || (end < l.size() && word(static_cast<unsigned char>(l[end]))))
                    continue;
                if (one)
                {
                    const std::string before = l.substr(at > 14 ? at - 14 : 0, at > 14 ? 14 : at);
                    const char b = at > 0 ? l[at - 1] : ' ', a = end < l.size() ? l[end] : ' ';
                    const bool quoted = (b == '"' || b == '\'' || b == '[' || b == '(' || b == '<') && (a == '"' || a == '\'' || a == ']' || a == ')' || a == '>');
                    const bool said = [&] {
                        for (const char *w : {"press ", "key ", "hit ", "hold ", "keys "})
                            if (before.size() >= std::string(w).size() && before.compare(before.size() - std::string(w).size(), std::string(w).size(), w) == 0)
                                return true;
                        return false;
                    }();
                    if (!quoted && !said)
                        continue;
                }
                std::istringstream words(sa_util::trimChars(raw, " \t\r\n#;*-=>"));
                std::vector<std::string> parts;
                for (std::string w; words >> w;)
                    parts.push_back(w);
                const std::string c = sa_util::join(parts, " "); // one space between words
                return c.size() > 100 ? sa_util::utf8Prefix(c, 97) + "..." : c;
            }
        }
        return {};
    }
}
