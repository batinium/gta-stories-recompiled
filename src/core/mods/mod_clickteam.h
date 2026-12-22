// [sa] Reading a "Clickteam Install Creator" installer (.exe) as an archive, for the mod installers (docs/MODS.md
// "Install Creator installers"). PARSING ONLY: the program is never run, no part of it is loaded as code, and nothing but the
// files its own table names is written. The file is untrusted input: every offset and size is checked against the file, the
// table is capped, a file gets the bytes its entry says, unsafe paths refuse the whole installer. The packed data goes through the decoders of
// the .7z reader (util/unarc_codecs.h).
//
// Format: a PE stub, the magic 77 77 67 54 29 48, then blocks `u16 id, u16 flags, u32 size, size bytes`. Block 0x143A (packed:
// u32 unpackedSize, u8 method 0 raw / 1 zlib / 2 bzip2, stream) is the file table: u16 count, u16 0, entries of u16 entrySize
// bytes with u32 unpackedSize, offset, packedSize at 0x18 and the Windows-1252 path at 0x40. Block 0x7F7F holds the files:
// after its first 4 bytes (which the block's size does not count) each file is `u8 method, stream`, packedSize bytes at offset.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace core::clickteam
{
    struct File
    {
        std::string rel;                 // UTF-8, forward slashes, safe to put below a folder
        uint64_t offset = 0, packed = 0; // in the installer file (absolute), the method byte included
        uint64_t size = 0;               // unpacked
    };

    // true: `exe` is an Install Creator installer this reader understands
    bool isInstaller(const std::filesystem::path &exe);

    // The files the installer would put into its folder; what goes into a folder of Windows itself ("#WINDIR#\...") is only counted,
    // and of two files of one name the first counts. "" or why not (one unsafe path refuses it all).
    std::string readTable(const std::filesystem::path &exe, std::vector<File> &out, size_t *windowsFiles = nullptr);

    // Unpacks `files` (some or all of readTable) into the empty folder `dest`. `piece` sees each piece before it is written and once more with `size` 0 when the file is done; a text back stops everything. "" or an error: then
    // nothing below `dest` may be used.
    using Piece = std::function<std::string(const File &file, const uint8_t *data, size_t size)>;
    std::string unpack(const std::filesystem::path &exe, const std::filesystem::path &dest, const std::vector<File> &files, const Piece &piece);
}
