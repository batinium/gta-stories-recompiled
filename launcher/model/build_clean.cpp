#include "model/build_clean.h"

#include "model/system.h"

#include <chrono>
#include <system_error>
#include <thread>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace launcher::buildclean
{
    namespace
    {
        // a symbolic link, or on Windows a junction or any other reparse point: never walked into
        bool isLink(const fs::path &p)
        {
            std::error_code ec;
            const fs::file_status s = fs::symlink_status(p, ec);
            if (!ec && fs::is_symlink(s))
                return true;
#ifdef _WIN32
            const DWORD a = GetFileAttributesW(p.c_str());
            return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
#else
            return false;
#endif
        }

        bool isRealDir(const fs::path &p)
        {
            std::error_code ec;
            return !isLink(p) && fs::is_directory(fs::symlink_status(p, ec));
        }

        // `inner` is `outer` or below it, both resolved
        bool pathWithin(const fs::path &inner, const fs::path &outer)
        {
            if (inner.empty() || outer.empty())
                return false;
            const fs::path rel = inner.lexically_relative(outer);
            return !rel.empty() && !rel.is_absolute() && *rel.begin() != "..";
        }

        uint64_t bytesInTree(const fs::path &dir)
        {
            uint64_t total = 0;
            std::error_code ec;
            for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
            {
                const fs::path &p = it->path();
                if (isLink(p))
                    continue;
                std::error_code e2;
                if (fs::is_directory(p, e2))
                    total += bytesInTree(p);
                else if (fs::is_regular_file(p, e2))
                {
                    const uintmax_t n = fs::file_size(p, e2);
                    if (!e2)
                        total += n;
                }
            }
            return total;
        }

        // "release" is renamed to this before anything in it goes
        const std::string kDeleting = ".deleting";

        // a virus scanner or the search index holds a file for a moment: asked a few times
        bool renamed(const fs::path &from, const fs::path &to, std::error_code &ec)
        {
            for (int i = 0; i < 5; ++i)
            {
                if (i)
                    std::this_thread::sleep_for(std::chrono::milliseconds(200));
                ec.clear();
                fs::rename(from, to, ec);
                if (!ec)
                    return true;
            }
            return false;
        }

        void makeWritable(const fs::path &p)
        {
            std::error_code ec;
            fs::permissions(p, fs::perms::owner_write, fs::perm_options::add, ec);
        }

        // removes the contents and the folder; a link is removed as a link
        bool deleteTree(const fs::path &dir, uint64_t &freed, std::string &error)
        {
            std::error_code ec;
            std::vector<fs::path> entries;
            for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
                entries.push_back(it->path());
            for (const fs::path &p : entries)
            {
                std::error_code e2;
                if (!isLink(p) && fs::is_directory(fs::symlink_status(p, e2)))
                {
                    if (!deleteTree(p, freed, error))
                        return false;
                    continue;
                }
                uintmax_t n = 0;
                if (!isLink(p))
                    n = fs::file_size(p, e2);
                e2.clear();
                fs::remove(p, e2);
                for (int i = 0; e2 && i < 5; ++i)
                {
                    if (i)
                        std::this_thread::sleep_for(std::chrono::milliseconds(200));
                    makeWritable(p);
                    e2.clear();
                    fs::remove(p, e2);
                }
                if (e2)
                {
                    error = pathText(p) + ": " + e2.message();
                    return false;
                }
                freed += n;
            }
            ec.clear();
            fs::remove(dir, ec);
            if (ec)
            {
                makeWritable(dir);
                ec.clear();
                fs::remove(dir, ec);
            }
            if (ec)
            {
                error = pathText(dir) + ": " + ec.message();
                return false;
            }
            return true;
        }
    }

    const std::vector<std::string> &cleanableNames()
    {
        static const std::vector<std::string> names = {"release", "pgo-gen", "release" + kDeleting, "pgo-gen" + kDeleting};
        return names;
    }

    Plan findBuildFiles(const fs::path &build)
    {
        Plan out;
        std::error_code ec;
        if (build.empty() || !fs::is_directory(build, ec))
            return out;
        const fs::path root = fs::weakly_canonical(build, ec);
        if (ec || root.empty() || root == root.root_path())
        {
            out.problem = "build folder";
            return out;
        }
        for (const std::string &name : cleanableNames())
        {
            const fs::path candidate = build / name;
            ec.clear();
            if (!fs::exists(fs::symlink_status(candidate, ec)))
                continue;
            // a link (or a junction) in this place: it is no folder of ours, whatever it points at
            if (!isRealDir(candidate))
            {
                out.problem = name;
                continue;
            }
            const fs::path resolved = fs::weakly_canonical(candidate, ec);
            if (ec || !pathWithin(resolved, root) || resolved == root || resolved.parent_path() != root)
            {
                out.problem = name;
                continue;
            }
            out.folders.push_back(candidate);
            out.bytes += bytesInTree(candidate);
        }
        return out;
    }

    bool run(const fs::path &build, uint64_t &freed, std::string &error, bool &inUse)
    {
        freed = 0;
        inUse = false;
        const Plan p = findBuildFiles(build);
        // what a delete that was stopped left behind: in nobody's way, and its name is needed
        std::vector<fs::path> whole;
        for (const fs::path &folder : p.folders)
            if (folder.extension() != kDeleting)
                whole.push_back(folder);
            else if (!deleteTree(folder, freed, error))
                return false;
        // Renamed first, all of them: Windows refuses that while anything in the folder is open, and then nothing is deleted. A build never
        // finds half a tree either: what is left when the delete itself stops has another name.
        std::vector<fs::path> going;
        for (const fs::path &folder : whole)
        {
            fs::path to = folder;
            to += kDeleting;
            std::error_code ec;
            if (!renamed(folder, to, ec))
            {
                error = pathText(folder) + ": " + ec.message();
#ifdef _WIN32
                inUse = true;
#endif
                for (size_t i = 0; i < going.size(); ++i)
                {
                    std::error_code back;
                    renamed(going[i], whole[i], back);
                }
                return false;
            }
            going.push_back(to);
        }
        for (const fs::path &folder : going)
            if (!deleteTree(folder, freed, error))
                return false;
        return true;
    }
}
