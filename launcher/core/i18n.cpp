#include "i18n.h"

#include "util/langfile.h" // the parser and the language choice, shared with the game (src/ui/gametext.cpp)

#include <algorithm>
#include <unordered_map>

namespace i18n
{
    namespace
    {
        using Catalog = sa_lang::Catalog;
        std::vector<Catalog> g_catalogs;
        std::vector<Language> g_languages;
        std::string g_current = "en";
        const Catalog *g_active = nullptr;
        std::unordered_map<const char *, const std::string *> g_cache; // literals: one lookup per text per language
    }

    void select(const std::string &wanted, const std::string &systemLanguage)
    {
        const Catalog *pick = sa_lang::pickLang(g_catalogs, wanted, systemLanguage);
        g_active = pick && pick->info.code != "en" ? pick : nullptr;
        g_current = pick ? pick->info.code : "en";
        g_cache.clear();
    }

    void init(const std::string &wanted, const std::string &extraFolder, const std::string &systemLanguage)
    {
        g_catalogs.clear();
        for (int i = 0; i < kEmbeddedCount; ++i)
            sa_lang::addCatalog(g_catalogs, sa_lang::parseLang(kEmbedded[i].text));
        if (!extraFolder.empty())
            sa_lang::addFolder(g_catalogs, std::filesystem::path(extraFolder));
        sa_lang::sortCatalogs(g_catalogs);
        g_languages.clear();
        for (const Catalog &c : g_catalogs)
            g_languages.push_back({c.info.code, c.info.name, c.info.beta});
        select(wanted, systemLanguage);
    }

    const std::vector<Language> &languages() { return g_languages; }
    const std::string &current() { return g_current; }

    const std::string &tr(const char *english)
    {
        static const std::string empty;
        if (!english)
            return empty;
        const auto hit = g_cache.find(english);
        if (hit != g_cache.end())
            return *hit->second;
        static std::unordered_map<std::string, std::string> keep; // the English texts themselves (stable references)
        const std::string *found = nullptr;
        if (g_active)
        {
            const auto it = g_active->lines.find(english);
            if (it != g_active->lines.end())
                found = &it->second;
        }
        if (!found)
            found = &keep.emplace(english, english).first->second;
        g_cache[english] = found;
        return *found;
    }

    const std::string &tr(const std::string &english)
    {
        static std::unordered_map<std::string, std::string> keep;
        if (g_active)
        {
            const auto it = g_active->lines.find(english);
            if (it != g_active->lines.end())
                return it->second;
        }
        return keep.emplace(english, english).first->second;
    }

    std::string fmt(const std::string &pattern, std::initializer_list<std::string> values) { return sa_lang::fillValues(pattern, values); }

    std::string trn(const char *one, const char *other, long n) { return fmt(tr(n == 1 ? one : other), {std::to_string(n)}); }
}
