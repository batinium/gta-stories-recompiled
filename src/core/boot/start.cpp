// See start.h.
#include "core/boot/start.h"

#include "platform/platform.h"
#include "settings/settings.h"
#include "util/env.h"
#include "util/sha1.h"
#if defined(__linux__) || defined(__FreeBSD__)
#include "util/exe_path.h"
#endif

#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iostream>

#if defined(__APPLE__)
#include <mach-o/dyld.h> // _NSGetExecutablePath
#endif
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace core::boot
{
    fs::path exeDirectory(const char *appDirEnv)
    {
#if defined(__ANDROID__) || defined(SA_IOS)
        if (const char *app = appDirEnv ? sa_env::nonEmpty(appDirEnv) : nullptr)
            return fs::path(app);
#else
        (void)appDirEnv;
#endif
#if defined(_WIN32)
        wchar_t buffer[MAX_PATH];
        const DWORD n = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
        if (n > 0 && n < MAX_PATH)
            return fs::path(buffer).parent_path();
#elif defined(__linux__) || defined(__FreeBSD__)
        if (const std::string self = sa_util::selfExePath(); !self.empty())
            return fs::path(self).parent_path();
#elif defined(__APPLE__)
        uint32_t size = 0;
        _NSGetExecutablePath(nullptr, &size);
        std::string buffer(size, '\0');
        if (_NSGetExecutablePath(buffer.data(), &size) == 0)
        {
            std::error_code ec;
            const fs::path self = fs::canonical(fs::path(buffer.c_str()), ec);
            if (!ec && !self.empty())
                return self.parent_path();
        }
#endif
        return fs::current_path();
    }

    fs::path isoFromIni(const fs::path &ini)
    {
        std::ifstream in(ini);
        std::string line;
        while (std::getline(in, line))
        {
            if (line.rfind("iso=", 0) == 0)
            {
                std::string value = line.substr(4);
                while (!value.empty() && (value.back() == '\r' || value.back() == ' ' || value.back() == '"'))
                    value.pop_back();
                if (!value.empty() && value.front() == '"')
                    value.erase(0, 1);
                return fs::u8path(value);
            }
        }
        return {};
    }

    fs::path firstIsoIn(const fs::path &dir)
    {
        fs::path compressed;
        std::error_code ec;
        for (const auto &entry : fs::directory_iterator(dir, ec))
        {
            std::string ext = entry.path().extension().string();
            for (char &c : ext)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (entry.is_regular_file() && ext == ".iso")
                return entry.path();
            if (entry.is_regular_file() && ext == ".chd" && compressed.empty())
                compressed = entry.path();
        }
        return compressed;
    }

    fs::path locateIso(int argc, char *argv[], const DiscSearch &search)
    {
        if (argc >= 2 && argv[1] && argv[1][0])
            return fs::u8path(argv[1]);
        if (const char *named = search.env ? sa_env::nonEmpty(search.env) : nullptr)
            return fs::u8path(named);
        if (!search.ini.empty())
            if (fs::path p = isoFromIni(search.ini); !p.empty())
                return p;
        for (const fs::path &dir : search.folders)
            if (!dir.empty())
                if (fs::path p = firstIsoIn(dir); !p.empty())
                    return p;
        return {};
    }

    int stageElf(const gtasa::IsoImage &iso, const Disc &disc, const fs::path &out, std::string &error)
    {
        gtasa::IsoEntry entry;
        if (!iso.find(disc.elfName, entry))
        {
            error = std::string(disc.elfName) + " not found: this is not " + disc.title + " (USA)";
            return kWrongDisc;
        }
        std::vector<uint8_t> elf(entry.size);
        // a read that fails (a damaged or cut-off image) is that, not another build of the game
        if (!iso.readBytes(uint64_t(entry.lba) * gtasa::IsoImage::kSectorSize, elf.size(), elf.data()))
        {
            error = "cannot read " + std::string(disc.elfName) + " from the disc image: is the file complete?";
            return kDiscUnreadable;
        }
        const std::string sha1 = gtasa::sha1Hex(elf.data(), elf.size());
        if (sha1 != disc.elfSha1)
        {
            error = "unsupported game build (executable sha1 " + sha1 + ")";
            return kWrongDisc;
        }
        std::error_code ec;
        if (fs::exists(out, ec) && fs::file_size(out, ec) == elf.size())
            return 0;
        fs::create_directories(out.parent_path(), ec);
        std::ofstream file(out, std::ios::binary);
        file.write(reinterpret_cast<const char *>(elf.data()), static_cast<std::streamsize>(elf.size()));
        if (!file.good())
        {
            error = "cannot write " + out.string();
            return kError;
        }
        return 0;
    }

    bool MappedDisc::findFile(std::string_view ps2Path, uint32_t &lsn, uint32_t &sizeBytes, bool &isDirectory) const
    {
        const bool layer = m_layer && m_layer->active();
        gtasa::IsoEntry entry;
        if (!m_iso.find(ps2Path, entry))
        {
            if (!layer || !m_layer->extra(gtasa::IsoImage::normalizePath(ps2Path), lsn, sizeBytes))
                return false;
            isDirectory = false;
            return true;
        }
        lsn = entry.lba;
        sizeBytes = entry.size;
        isDirectory = entry.isDirectory;
        if (layer && !isDirectory)
            m_layer->replace(gtasa::IsoImage::normalizePath(ps2Path), lsn, sizeBytes);
        return true;
    }

    bool MappedDisc::readBytes(uint64_t offset, size_t byteCount, void *destination) const
    {
        if (m_layer && m_layer->active()) // the disc's bytes with the layer's files laid over them
            return m_layer->read(offset, byteCount, destination);
        return m_iso.readBytes(offset, byteCount, destination);
    }

    uint32_t MappedDisc::totalSectors() const { return m_layer && m_layer->active() ? m_layer->totalSectors() : m_iso.totalSectors(); }

    bool MappedDisc::listDirectory(std::string_view ps2Path, std::vector<DirEntry> &out) const
    {
        const gtasa::IsoImage::Children *kids = m_iso.children(ps2Path);
        if (!kids)
            return false;
        out.clear();
        out.reserve(kids->size());
        for (const auto &[name, entry] : *kids)
            out.push_back(DirEntry{name, entry.lba, entry.size, entry.isDirectory});
        if (m_layer && m_layer->active())
            m_layer->patchListing(ps2Path, out);
        return true;
    }

    void restoreWindowPlacement()
    {
        platform::WindowPlacement p;
        p.display = settings::state("window.display");
        p.displayX = std::atoi(settings::state("window.display_x").c_str());
        p.displayY = std::atoi(settings::state("window.display_y").c_str());
        p.x = std::atoi(settings::state("window.x").c_str());
        p.y = std::atoi(settings::state("window.y").c_str());
        p.width = std::atoi(settings::state("window.width").c_str());
        p.height = std::atoi(settings::state("window.height").c_str());
        p.maximized = settings::state("window.maximized") == "1";
        if (!p.display.empty() && p.width > 0 && p.height > 0)
            platform::setStartPlacement(p);
        platform::onPlacementChanged([](const platform::WindowPlacement &now) {
            settings::setState({
                {"window.display", now.display},
                {"window.display_x", std::to_string(now.displayX)},
                {"window.display_y", std::to_string(now.displayY)},
                {"window.x", std::to_string(now.x)},
                {"window.y", std::to_string(now.y)},
                {"window.width", std::to_string(now.width)},
                {"window.height", std::to_string(now.height)},
                {"window.maximized", now.maximized ? "1" : "0"},
            });
        });
    }

    bool isSettingsDump(int argc, char *argv[])
    {
        for (int i = 1; i < argc; ++i)
            if (argv[i] && std::string(argv[i]) == "--dump-settings-json")
                return true;
        return false;
    }

    void dumpSettingsAndExit(int argc, char *argv[], const std::vector<std::pair<std::string, std::string>> &header)
    {
        for (int i = 1; i < argc; ++i)
            if (argv[i] && std::string(argv[i]) == "--dump-settings-json")
            {
                if (i + 1 < argc && argv[i + 1] && argv[i + 1][0] && argv[i + 1][0] != '-')
                {
                    std::ofstream file(fs::u8path(argv[i + 1]), std::ios::binary | std::ios::trunc);
                    settings::writeJson(file, header);
                    file.close(); // _Exit flushes nothing
                    std::_Exit(file.good() ? 0 : 1);
                }
                settings::writeJson(std::cout, header);
                std::cout.flush();
                std::_Exit(0);
            }
    }
}
