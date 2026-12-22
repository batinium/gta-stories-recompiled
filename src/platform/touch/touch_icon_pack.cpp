#include "platform/touch/touch_icon_pack.h"

#include "platform/touch/touch_icons.h"
#include "util/u8path.h"
#include "util/zip.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

namespace touch::icons
{
// Only the files a button can use are written, under their own names: nothing in the archive chooses a path.
    // "" and the pack's name, or why not.
    std::string importPack(const std::string &bytes, const std::string &packs, const Inflate &inflate, std::string &name)
    {
        namespace fs = std::filesystem;
        constexpr uint64_t kMaxZip = 32u << 20, kMaxSvg = 1u << 20;
        if (packs.empty() || bytes.empty() || bytes.size() > kMaxZip)
            return "The file cannot be read (or is over 32 MB).";
        std::error_code ec;
        const fs::path root = sa_util::pathOf(packs);
        fs::create_directories(root, ec);
        const fs::path staging = root / ".import";
        fs::remove_all(staging, ec);
        fs::create_directories(staging, ec);
            std::string why;
        int good = 0;
        {
            std::istringstream in(bytes);
        uint64_t fileSize = 0;
        sa_util::zip::End end;
        std::vector<uint8_t> dirBytes;
        std::string folder;
        if (!sa_util::zip::openArchive(in, fileSize, end, dirBytes, 4000, kMaxZip, "zip64").empty())
            why = "Not a zip file.";
        else
        {
            const std::vector<std::string> &jobs = builtinNames();
            size_t pos = 0;
            sa_util::zip::DirEntry e;
            for (uint64_t i = 0; i < end.entries && sa_util::zip::readDirEntry(dirBytes, pos, e) == sa_util::zip::DirRead::Ok; ++i)
            {
                const fs::path p = sa_util::pathOf(e.name);
                std::string job = sa_util::u8(p.stem());
                std::transform(job.begin(), job.end(), job.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                std::string ext = sa_util::u8(p.extension());
                std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (ext != ".svg" || (e.flags & 1) || (e.method != 0 && e.method != 8) || e.size > kMaxSvg || e.compressed > kMaxSvg ||
                    std::find(jobs.begin(), jobs.end(), job) == jobs.end() || e.name.rfind("__MACOSX", 0) == 0)
                    continue;
                std::vector<uint8_t> data, alpha;
                if (!sa_util::zip::readEntry(in, fileSize, job, e.localOffset, e.method, e.compressed, e.size, e.crc, inflate, data).empty())
                    continue;
                const std::string svg(data.begin(), data.end());
                if (!rasterizeSvg(svg, 32, alpha))
                    continue;
                std::ofstream(staging / (job + ".svg"), std::ios::binary) << svg;
                ++good;
                if (folder.empty() && p.has_parent_path())
                    folder = sa_util::u8(p.parent_path().filename());
            }
            if (!good)
                why = "No usable pictures: .svg files named like fire.svg or jump.svg.";
        }
        for (const char c : folder)
            if (std::isalnum(static_cast<unsigned char>(c)) || c == ' ' || c == '-' || c == '_')
                name += c;
        if (why.empty())
        {
            if (name.empty() || name == "icons")
                name = "My pack";
            if (name.size() > 40)
                name.resize(40);
            fs::remove_all(root / sa_util::pathOf(name), ec); // the same pack again: replaced
            fs::rename(staging, root / sa_util::pathOf(name), ec);
            if (ec)
                why = "The pack cannot be saved.";
        }
        fs::remove_all(staging, ec);
        return why;
    }
}
}
