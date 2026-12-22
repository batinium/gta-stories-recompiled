// [core] Script collections in a mod's folder and their config files (collections.h).
#include "core/scripts/collections.h"

#include "util/file_io.h"
#include "util/str.h"
#include "util/u8path.h"

#include <algorithm>
#include <map>
#include <set>

namespace fs = std::filesystem;

namespace core::scripts
{
    const std::string *Config::value(const std::string &key) const
    {
        for (const auto &[k, v] : pairs)
            if (k == key)
                return &v;
        return nullptr;
    }

    std::vector<std::string> Config::values(const std::string &key) const
    {
        std::vector<std::string> out;
        for (const auto &[k, v] : pairs)
            if (k == key)
                out.push_back(v);
        return out;
    }

    Config parseConfig(std::string_view text)
    {
        Config c;
        c.missing = false;
        size_t at = 0;
        while (at < text.size())
        {
            size_t end = text.find('\n', at);
            if (end == std::string_view::npos)
                end = text.size();
            std::string line(text.substr(at, end - at));
            at = end + 1;
            // a comment ends the line, outside quotes
            bool quoted = false;
            for (size_t i = 0; i < line.size(); ++i)
                if (line[i] == '"')
                    quoted = !quoted;
                else if (!quoted && (line[i] == '#' || line[i] == ';'))
                {
                    line.resize(i);
                    break;
                }
            line = sa_util::trim(line);
            if (line.empty() || line[0] == '[')
                continue;
            size_t k = 0;
            while (k < line.size() && !std::isspace(static_cast<unsigned char>(line[k])) && line[k] != '=' && line[k] != ':')
                ++k;
            std::string key = line.substr(0, k), value = line.substr(k);
            value = sa_util::trim(value);
            if (!value.empty() && (value[0] == '=' || value[0] == ':'))
                value = sa_util::trim(value.substr(1));
            if (value.size() >= 2 && value.front() == '"' && value.back() == '"')
                value = value.substr(1, value.size() - 2);
            if (!key.empty())
                c.pairs.emplace_back(std::move(key), std::move(value));
        }
        return c;
    }

    Config readConfig(const fs::path &file)
    {
        std::error_code ec;
        if (!fs::is_regular_file(file, ec))
            return {};
        return parseConfig(sa_util::readFile(file));
    }

    namespace
    {
        std::string relOf(const fs::path &p, const fs::path &root) { return sa_util::u8Generic(p.lexically_relative(root)); }
        bool isLuaFile(const fs::path &p) { return sa_util::lower(sa_util::u8(p.extension())) == ".lua"; }
        bool insideFolder(const fs::path &file, const fs::path &folder)
        {
            const std::string f = sa_util::u8Generic(file), d = sa_util::u8Generic(folder);
            return f.size() > d.size() && f.compare(0, d.size(), d) == 0 && f[d.size()] == '/';
        }
        fs::path configIn(const fs::path &folder)
        {
            std::error_code ec;
            for (const char *name : {"config.txt", "config.ini"})
                if (fs::is_regular_file(folder / name, ec))
                    return folder / name;
            return {};
        }

        Collection folderCollection(const fs::path &folder)
        {
            Collection c;
            c.root = folder;
            c.name = sa_util::u8(folder.filename());
            if (const fs::path cfg = configIn(folder); !cfg.empty())
                c.config = readConfig(cfg);
            for (const char *key : {"pre_init_script", "init_script", "main_script"}) // in this order, before the game's scripts run
                for (std::string m : c.config.values(key))
                    if (!m.empty())
                    {
                        std::replace(m.begin(), m.end(), '\\', '/');
                        c.main.push_back(m);
                    }
            std::error_code ec;
            if (c.config.values("main_script").empty() && fs::is_regular_file(folder / "main.lua", ec))
                c.main.push_back("main.lua");
            return c;
        }

        Collection loneCollection(const fs::path &file)
        {
            Collection c;
            c.root = file.parent_path();
            c.name = sa_util::u8(file.stem());
            c.main.push_back(sa_util::u8(file.filename()));
            c.alone = true;
            return c;
        }
    }

    std::vector<Collection> findCollections(const fs::path &modRoot, const Layout &layout)
    {
        std::vector<fs::path> scripts, folders;
        std::set<fs::path> loaderScripts; // <loader>/scripts folders
        std::error_code ec;
        for (fs::recursive_directory_iterator it(modRoot, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
        {
            std::error_code e2;
            const std::string leaf = sa_util::lower(sa_util::u8(it->path().filename()));
            if (it->is_directory(e2))
            {
                if (leaf == "scripts" && !layout.loaderFolder.empty() && sa_util::lower(sa_util::u8(it->path().parent_path().filename())) == layout.loaderFolder)
                    loaderScripts.insert(it->path());
                continue;
            }
            if (it->is_regular_file(e2) && isLuaFile(it->path()))
                scripts.push_back(it->path());
        }
        std::sort(scripts.begin(), scripts.end());

        std::vector<Collection> out;
        const auto taken = [&](const fs::path &file) {
            return std::any_of(out.begin(), out.end(), [&](const Collection &c) { return c.alone ? c.root / c.main[0] == file : insideFolder(file, c.root); });
        };
        // 1. what lies in the loader's own folder: each folder a collection, each script alone one
        for (const fs::path &dir : loaderScripts)
        {
            std::vector<fs::path> inside;
            for (const fs::directory_entry &d : fs::directory_iterator(dir, ec))
                inside.push_back(d.path());
            std::sort(inside.begin(), inside.end());
            for (const fs::path &p : inside)
            {
                std::error_code e2;
                if (fs::is_directory(p, e2))
                    out.push_back(folderCollection(p));
                else if (isLuaFile(p))
                    out.push_back(loneCollection(p));
            }
        }
        // 2. elsewhere: a folder with main.lua or a config file, the outermost first
        std::vector<fs::path> roots;
        for (const fs::path &s : scripts)
        {
            const std::string rel = relOf(s, modRoot);
            if (taken(s) || (layout.takenElse && layout.takenElse(rel)))
                continue;
            for (fs::path dir = s.parent_path();; dir = dir.parent_path())
            {
                std::error_code e2;
                if (fs::is_regular_file(dir / "main.lua", e2) || !configIn(dir).empty())
                    roots.push_back(dir);
                if (dir == modRoot || dir.empty() || !insideFolder(dir, modRoot))
                    break;
            }
        }
        std::sort(roots.begin(), roots.end(), [](const fs::path &a, const fs::path &b) {
            const size_t da = sa_util::u8Generic(a).size(), db = sa_util::u8Generic(b).size();
            return da != db ? da < db : a < b;
        });
        roots.erase(std::unique(roots.begin(), roots.end()), roots.end());
        for (const fs::path &r : roots)
            if (!taken(r / "x") && !(r != modRoot && taken(r)))
            {
                Collection c = folderCollection(r);
                if (r == modRoot)
                    c.name = sa_util::u8(modRoot.filename());
                if (!c.main.empty())
                    out.push_back(std::move(c));
            }
        // 3. scripts left over: each alone
        for (const fs::path &s : scripts)
            if (!taken(s) && !(layout.takenElse && layout.takenElse(relOf(s, modRoot))))
                out.push_back(loneCollection(s));
        return out;
    }

    bool inCollection(const std::vector<Collection> &collections, const fs::path &file)
    {
        return std::any_of(collections.begin(), collections.end(), [&](const Collection &c) { return c.alone ? c.root / c.main[0] == file : insideFolder(file, c.root); });
    }
}
