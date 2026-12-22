// [shared] The start of every game's program (docs/SHARED_CODE.md): where the program is, which disc image to use, the game's
// executable checked and copied out of it, the disc as the game sees it, the window where it was. What differs comes in as values:
// the game's disc (Disc), the places it looks for an image (DiscSearch), its own layer of mod files (DiscLayer). Each game keeps its
// own data folder and its own settings file: nothing here decides where a player's saves are.
#pragma once

#include "disc/iso_image.h"
#include "runtime/ps2_disc_image.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace core::boot
{
    // The program's exit code for a start that never reached the game (the launchers name the reason by it)
    enum Exit : int
    {
        kOk = 0,
        kError = 1,           // anything else (an exception, the runtime stopping)
        kNoDisc = 2,          // no disc image given or found
        kDiscUnreadable = 3,  // the image cannot be opened, or the executable on it cannot be read
        kWrongDisc = 4,       // not the game's executable, or another build of it
        kInitFailed = 5,      // the runtime (window, renderer, sound) could not start
    };

    // The one build of the game the recompiled code belongs to
    struct Disc
    {
        const char *title;   // in messages: "<title> (USA)"
        const char *elfName; // the boot executable on the disc
        const char *elfSha1; // of that file
    };

    // The program's folder. On a phone the app's own folder instead, which `appDirEnv` names (the system's app_process is no place
    // for files; an iPhone app's bundle cannot be written).
    std::filesystem::path exeDirectory(const char *appDirEnv);

    // Where a game looks for its disc image, after the command line's first argument
    struct DiscSearch
    {
        const char *env = nullptr;                  // a variable that names the image
        std::filesystem::path ini;                  // a file whose iso= line names it (the launcher writes it)
        std::vector<std::filesystem::path> folders; // the first .iso (else .chd) in each, in turn
    };
    // Empty when nothing was found.
    std::filesystem::path locateIso(int argc, char *argv[], const DiscSearch &search);
    std::filesystem::path isoFromIni(const std::filesystem::path &ini); // iso= of the file, quotes taken off
    std::filesystem::path firstIsoIn(const std::filesystem::path &dir); // the first *.iso, else the first *.chd

    // Writes the game's executable from the disc to `out` (the runtime loads it from a file; kept when one of the same size is
    // there). 0, or the exit code for the failure with `error` set.
    int stageElf(const gtasa::IsoImage &iso, const Disc &disc, const std::filesystem::path &out, std::string &error);

    // A game's files over the disc's (mods): MappedDisc asks it first while active().
    class DiscLayer
    {
    public:
        virtual ~DiscLayer() = default;
        virtual bool active() const = 0;
        // `key` is IsoImage::normalizePath's. A file of the disc: its place may move to the layer's (lsn and size changed, or not).
        virtual void replace(const std::string &key, uint32_t &lsn, uint32_t &sizeBytes) const = 0;
        // A file the disc does not have: true when the layer has it.
        virtual bool extra(const std::string &key, uint32_t &lsn, uint32_t &sizeBytes) const = 0;
        virtual bool read(uint64_t offset, size_t byteCount, void *destination) const = 0;
        virtual uint32_t totalSectors() const = 0;
        virtual void patchListing(std::string_view ps2Path, std::vector<IPS2DiscImage::DirEntry> &out) const = 0;
    };

    // The disc as the game reads it: the image, and the layer's files where it has them.
    class MappedDisc final : public IPS2DiscImage
    {
    public:
        explicit MappedDisc(const gtasa::IsoImage &iso, const DiscLayer *layer = nullptr) : m_iso(iso), m_layer(layer) {}
        bool findFile(std::string_view ps2Path, uint32_t &lsn, uint32_t &sizeBytes, bool &isDirectory) const override;
        bool readBytes(uint64_t offset, size_t byteCount, void *destination) const override;
        uint32_t totalSectors() const override;
        bool listDirectory(std::string_view ps2Path, std::vector<DirEntry> &out) const override;

    private:
        const gtasa::IsoImage &m_iso;
        const DiscLayer *m_layer;
    };

    // The window opens where it was last closed (monitor, position, size, maximized): window.* lines of the settings file, written
    // whenever the window settles somewhere new. Deleting them resets it. After settings::load.
    void restoreWindowPlacement();

    // --dump-settings-json [FILE] among the arguments: the settings registry and the file's values as JSON on stdout or into FILE,
    // `header` first, then the program ends; nothing else starts. The launcher's game settings sheet reads it. False when not asked.
    bool isSettingsDump(int argc, char *argv[]);
    void dumpSettingsAndExit(int argc, char *argv[], const std::vector<std::pair<std::string, std::string>> &header);
}
