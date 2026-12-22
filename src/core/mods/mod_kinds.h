// What a game's mods are made of besides the files every RenderWare game has (docs/SHARED_CODE.md "Values handed to install()"): the
// installer (mod_install.cpp), the "did it change" print (mod_status.h) and the launcher's list ask here. San Andreas' kinds are the
// installer's own and need nothing. Another game's descriptor hands its lists in once, before the first install or list, in the game and
// in the launcher alike (both must count the same files).
#pragma once

#include <string>
#include <string_view>

namespace core::modkinds
{
    // each list: lower-case words with a space before, between and after them (" .lur .cat "); "" for none
    struct Kinds
    {
        const char *files = "";    // more file types a mod is made of
        const char *folders = "";  // more folders of the game's own tree: a part of one mod, never a mod of their own
        const char *wrappers = ""; // a folder around it all that is only the game's name ("|" between them, they may hold spaces)
        // [bully] a mod of the game's own folders whose other folders hold mod files: those are other versions of it (one part each,
        // installed switched off; mod_install.h versionFolders)
        bool versionFolders = false;
    };
    inline Kinds &kindsStore()
    {
        static Kinds k;
        return k;
    }
    inline const Kinds &ofGame() { return kindsStore(); }
    inline void use(const Kinds &k) { kindsStore() = k; }

    inline bool wordInList(std::string_view list, const std::string &word)
    {
        return !word.empty() && word.find(' ') == std::string::npos && list.find(" " + word + " ") != std::string_view::npos;
    }
    inline bool isOfGame(const std::string &ext) { return wordInList(ofGame().files, ext); }
    inline bool isFolder(const std::string &lowerName) { return wordInList(ofGame().folders, lowerName); }
    inline bool isWrapper(const std::string &lowerName)
    {
        return !lowerName.empty() && std::string_view(ofGame().wrappers).find("|" + lowerName + "|") != std::string_view::npos;
    }
}
