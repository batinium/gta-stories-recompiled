// [core] Script collections inside a mod, as the PC script loaders of the Lua 5.0 games lay them out: a folder (a mod's whole
// folder, or one below the loader's own folder) with a main script and an optional config file, or one script file alone.
// Plain key/value config files go with them. No game's name: the loader's folder name comes in with Layout.
//
//   <mod>/<loader folder>/scripts/<collection>/main.lua      a collection; config.txt or config.ini beside it
//   <mod>/<loader folder>/scripts/<name>.lua                 a collection of one script
//   <mod>/main.lua, <mod>/<any folder>/main.lua              a collection where it lies (the outermost one wins)
//   <mod>/<name>.lua with no main.lua above it              a collection of one script
// Files a game takes another way (its own scripts by name) are kept out by the caller.
#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace core::scripts
{
    // "key value", "key = value" or "key: value" a line; '#' or ';' starts a comment, "[section]" lines are skipped, a value may be
    // in quotes, a key may come several times. Keys are as written (case counts).
    struct Config
    {
        bool missing = true;
        std::vector<std::pair<std::string, std::string>> pairs;
        const std::string *value(const std::string &key) const; // the first, null if none
        std::vector<std::string> values(const std::string &key) const;
    };
    Config parseConfig(std::string_view text);
    Config readConfig(const std::filesystem::path &file);

    struct Collection
    {
        std::string name;              // the folder's or the file's name without .lua
        std::filesystem::path root;    // the folder; a script alone: the folder it lies in
        std::vector<std::string> main; // the scripts it starts, in order: pre_init_script, init_script, main_script (main.lua); below root
        Config config;                 // config.txt or config.ini; missing for a script alone
        bool alone = false;            // one script file
    };
    struct Layout
    {
        std::string loaderFolder;                               // "_name_of_loader" (lower case)
        std::function<bool(const std::string &rel)> takenElse;  // a .lua the game takes another way ('/' between folders, below the mod)
    };
    // The collections of one mod's folder, in the order of their paths
    std::vector<Collection> findCollections(const std::filesystem::path &modRoot, const Layout &layout);
    // whether `file` (a path below the mod) belongs to one of them
    bool inCollection(const std::vector<Collection> &collections, const std::filesystem::path &file);
}
