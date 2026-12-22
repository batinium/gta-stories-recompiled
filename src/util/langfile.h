// [sa] The translation file format and the language choice, shared by the launcher (launcher/core/i18n.cpp, its texts in
// launcher/lang/*.lang) and the game (src/ui/gametext.cpp, the in-game menus' texts in src/ui/lang/*.lang). Header-only,
// standard C++: ONE parser, so a file means the same in both programs and tools/i18n.py reads the same format.
//
// A .lang file: "# comment" lines, "@code es", "@name Espanol" (the language's own name), optional "@beta 1" (a new
// translation nobody native has proofread yet: the launcher's Language page marks it), then one line per text:
//     English text<TAB>Translation          (\n, \t and \\ are escapes; {0} {1} stand for values the code puts in)
// The English text in the code is the key; a language without a line for a text shows the English.
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace sa_lang
{
    struct Info
    {
        std::string code; // "es", "pt-BR"
        std::string name; // in its own language: "Espanol"
        bool beta = false; // "@beta 1"
    };

    struct Catalog
    {
        Info info;
        std::unordered_map<std::string, std::string> lines; // English text -> translation (never empty)
    };

    // \n \t \\ (and any other escaped character as itself)
    inline std::string unescape(const std::string &s)
    {
        std::string out;
        for (size_t i = 0; i < s.size(); ++i)
        {
            if (s[i] == '\\' && i + 1 < s.size())
            {
                const char c = s[++i];
                out += c == 'n' ? '\n' : c == 't' ? '\t' : c;
            }
            else
                out += s[i];
        }
        return out;
    }

    // the text of one .lang file
    inline Catalog parseLang(const std::string &text)
    {
        Catalog c;
        std::istringstream in(text);
        std::string line;
        while (std::getline(in, line))
        {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            if (line.empty() || line[0] == '#')
                continue;
            if (line[0] == '@')
            {
                const size_t sp = line.find(' ');
                const std::string key = line.substr(1, sp == std::string::npos ? std::string::npos : sp - 1);
                const std::string value = sp == std::string::npos ? "" : line.substr(sp + 1);
                if (key == "code")
                    c.info.code = value;
                else if (key == "name")
                    c.info.name = value;
                else if (key == "beta")
                    c.info.beta = !value.empty() && value[0] != '0';
                continue;
            }
            const size_t tab = line.find('\t');
            if (tab == std::string::npos)
                continue;
            const std::string value = unescape(line.substr(tab + 1));
            if (!value.empty())
                c.lines[unescape(line.substr(0, tab))] = value;
        }
        return c;
    }

    // adds a catalog; one with the same code replaces the old one (a file in the data folder over the built-in one)
    inline void addCatalog(std::vector<Catalog> &all, Catalog c)
    {
        if (c.info.code.empty())
            return;
        for (Catalog &old : all)
            if (old.info.code == c.info.code)
            {
                old = std::move(c);
                return;
            }
        all.push_back(std::move(c));
    }

    // every *.lang file of a folder (a missing folder adds nothing)
    inline void addFolder(std::vector<Catalog> &all, const std::filesystem::path &folder)
    {
        std::error_code ec;
        if (folder.empty())
            return;
        for (const auto &e : std::filesystem::directory_iterator(folder, ec))
            if (e.path().extension() == ".lang")
            {
                std::ifstream f(e.path(), std::ios::binary);
                std::ostringstream s;
                s << f.rdbuf();
                addCatalog(all, parseLang(s.str()));
            }
    }

    // English first (added empty when no file has it), the others by their own name
    inline void sortCatalogs(std::vector<Catalog> &all)
    {
        if (std::none_of(all.begin(), all.end(), [](const Catalog &c) { return c.info.code == "en"; }))
        {
            Catalog en;
            en.info = {"en", "English", false};
            all.insert(all.begin(), std::move(en));
        }
        std::stable_sort(all.begin(), all.end(), [](const Catalog &a, const Catalog &b) {
            return (a.info.code == "en") != (b.info.code == "en") ? a.info.code == "en" : a.info.name < b.info.name;
        });
    }

    // "pt_BR" -> "pt-br"
    inline std::string lowerCode(std::string s)
    {
        for (char &c : s)
        {
            c = char(std::tolower((unsigned char)c));
            if (c == '_')
                c = '-';
        }
        return s;
    }

    // The catalog for a wanted code (the setting, else the operating system's: "system" or empty = `systemLanguage`):
    // the exact code, else the same language ("es-MX" -> es), else the language's one regional file ("pt" -> pt-BR);
    // nullptr when there is none (English).
    inline const Catalog *pickLang(const std::vector<Catalog> &all, const std::string &wanted, const std::string &systemLanguage)
    {
        std::string want = lowerCode(wanted == "system" || wanted.empty() ? systemLanguage : wanted);
        if (want == "in" || want.rfind("in-", 0) == 0)
            want = "id" + want.substr(2); // Java's old code for Indonesian (older Android reports it)
        const Catalog *pick = nullptr;
        for (const Catalog &c : all)
            if (lowerCode(c.info.code) == want)
                pick = &c;
        if (!pick)
            for (const Catalog &c : all)
            {
                const std::string code = lowerCode(c.info.code);
                if (want.compare(0, code.size(), code) == 0 && (want.size() == code.size() || want[code.size()] == '-'))
                    pick = &c;
            }
        if (!pick)
            for (const Catalog &c : all)
                if (want.size() >= 2 && lowerCode(c.info.code).compare(0, 2, want, 0, 2) == 0 && lowerCode(c.info.code).find('-') == 2)
                    pick = &c;
        return pick;
    }

    // {0} {1}... (or {} in order) replaced by the values; word order differs between languages, so always number them
    inline std::string fillValues(const std::string &pattern, const std::string *values, size_t count)
    {
        std::string out;
        size_t seq = 0;
        for (size_t i = 0; i < pattern.size(); ++i)
        {
            if (pattern[i] == '{')
            {
                const size_t close = pattern.find('}', i);
                if (close != std::string::npos && close - i <= 3)
                {
                    const std::string n = pattern.substr(i + 1, close - i - 1);
                    const bool digits = n.find_first_not_of("0123456789") == std::string::npos;
                    const size_t index = n.empty() ? seq++ : digits ? size_t(std::atoi(n.c_str())) : size_t(-1);
                    if (index < count)
                    {
                        out += values[index];
                        i = close;
                        continue;
                    }
                }
            }
            out += pattern[i];
        }
        return out;
    }

    inline std::string fillValues(const std::string &pattern, std::initializer_list<std::string> values)
    {
        return fillValues(pattern, values.begin(), values.size());
    }
}
