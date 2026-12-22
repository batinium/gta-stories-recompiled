// [sa] See mod_clickteam.h. Untrusted input throughout: nothing here trusts a size, an offset or an index.
#include "core/mods/mod_clickteam.h"
#include "core/mods/mod_install.h" // safeRelativePath
#include "core/mods/mod_meta.h"    // cp1252
#include "util/bytes.h"            // le16 / le32
#include "util/str.h"              // lower, splitParts, appendUtf8
#include "util/u8path.h"           // pathOf
#include "util/unarc_codecs.h"     // Deflate and BZip2: the .7z reader's

#include <algorithm>
#include <cstring>
#include <fstream>
#include <memory>
#include <set>

namespace fs = std::filesystem;

namespace core::clickteam
{
    namespace
    {
        namespace ua = sa_util::unarc;
        constexpr uint8_t kMagic[6] = {0x77, 0x77, 0x67, 0x54, 0x29, 0x48};
        constexpr uint64_t kStubSearch = 8ull << 20; // the magic follows the PE stub
        constexpr uint64_t kMaxTable = 24ull << 20;  // the unpacked file table: at most 65535 entries of a header and a name
        constexpr uint64_t kMemory = 16ull << 20;    // what a decoder needs: BZip2's biggest block takes 4 MB
        constexpr int kMaxBlocks = 256;
        constexpr size_t kMaxName = 260;

        // One `u8 method, stream` of `packed` bytes at `offset`: exactly `size` bytes go to `sink`, piece by piece; false from it stops.
        // Throws ua::Failure for a stream that is damaged, too long or too short.
        template <class Sink> void unpackStream(ua::File &in, uint64_t offset, uint64_t packed, uint64_t size, const Sink &sink)
        {
            uint8_t method = 0;
            if (!packed)
                ua::damaged();
            in.readAt(offset, &method, 1);
            ua::Range raw(in, offset + 1, packed - 1);
            ua::Budget budget(kMemory);
            std::unique_ptr<ua::Source> decoder;
            ua::DeflateSource *zlib = nullptr;
            if (method == 1)
            {
                uint8_t h[2];
                if (raw.read(h, 2) != 2 || (h[0] & 0x0F) != 8 || ((h[0] << 8) | h[1]) % 31 || (h[1] & 0x20))
                    ua::damaged("a bad zlib start");
                decoder.reset(zlib = new ua::DeflateSource(raw, false, ~0ull, budget)); // to its own end, not only to `size`
            }
            else if (method == 2)
                decoder = std::make_unique<ua::Bzip2Source>(raw, budget, true);
            else if (method != 0)
                ua::damaged("a packing nobody knows");
            ua::Source &from = decoder ? *decoder : raw;
            std::vector<uint8_t> buf(1 << 16);
            uint64_t made = 0;
            uint32_t a = 1, b = 0; // zlib's Adler-32
            while (const size_t n = from.read(buf.data(), buf.size()))
            {
                made += n;
                if (made > size)
                    ua::damaged("a file is longer than the list says");
                for (size_t i = 0; zlib && i < n; ++i)
                {
                    a = (a + buf[i]) % 65521u;
                    b = (b + a) % 65521u;
                }
                if (!sink(buf.data(), n))
                    return;
            }
            if (made != size)
                ua::damaged("a file is shorter than the list says");
            if (zlib && zlib->trailer() != ((b << 16) | a))
                ua::damaged("a wrong checksum");
        }

        struct Layout
        {
            uint64_t table = 0, tableSize = 0, data = 0, dataSize = 0; // block payloads
        };
        bool walk(ua::File &in, uint64_t at, Layout &l)
        {
            l = {};
            for (int i = 0; i < kMaxBlocks && at + 8 <= in.size(); ++i)
            {
                uint8_t h[8];
                in.readAt(at, h, 8);
                const uint16_t id = sa_util::le16(h);
                const uint64_t size = sa_util::le32(h + 4);
                if (size > in.size() - at - 8)
                    return false;
                if (id == 0x143A)
                    l.table = at + 8, l.tableSize = size;
                if (id == 0x7F7F)
                    l.data = at + 8, l.dataSize = size;
                if (l.table && l.data)
                    return l.tableSize > 5 && l.dataSize > 0;
                at += 8 + size;
            }
            return false;
        }

        bool findBlocks(ua::File &in, Layout &l)
        {
            uint8_t mz[2];
            if (in.size() < 64)
                return false;
            in.readAt(0, mz, 2);
            if (mz[0] != 'M' || mz[1] != 'Z')
                return false;
            std::vector<uint8_t> stub(static_cast<size_t>(std::min<uint64_t>(in.size(), kStubSearch)));
            in.readAt(0, stub.data(), stub.size());
            auto from = stub.begin();
            for (int tries = 0; tries < 16; ++tries)
            {
                from = std::search(from, stub.end(), std::begin(kMagic), std::end(kMagic));
                if (from == stub.end())
                    return false;
                if (walk(in, static_cast<uint64_t>(from - stub.begin()) + sizeof(kMagic), l))
                    return true;
                ++from;
            }
            return false;
        }

        // the installers' rule for a path, and what only Windows would make of one: a ':' (drive, stream), and a part that ends in a dot or
        // space, which Windows drops, so that ".. " would climb
        bool safePath(const std::string &name, std::string &rel)
        {
            if (name.find(':') != std::string::npos || !core::modinstall::safeRelativePath(name, rel) || rel.empty())
                return false;
            for (const std::string &part : sa_util::splitParts(rel, '/'))
                if (part.empty() || part.back() == '.' || part.back() == ' ')
                    return false;
            return true;
        }

        std::string readFileList(ua::File &in, std::vector<File> &out, size_t *windowsFiles)
        {
            Layout l;
            if (!findBlocks(in, l))
                return "not an Install Creator installer (or a damaged one)";
            uint8_t h[4];
            in.readAt(l.table, h, 4);
            const uint64_t size = sa_util::le32(h);
            if (size < 4 || size > kMaxTable)
                ua::damaged("the size of its list");
            std::vector<uint8_t> t;
            unpackStream(in, l.table + 4, l.tableSize - 4, size, [&](const uint8_t *p, size_t n) { return t.insert(t.end(), p, p + n), true; });
            std::set<std::string> seen;
            size_t at = 4;
            for (uint32_t left = sa_util::le16(t.data()); left; --left)
            {
                if (at + 2 > t.size())
                    ua::damaged("its list");
                const size_t n = sa_util::le16(t.data() + at);
                if (n <= 0x40 || n > t.size() - at)
                    ua::damaged("its list");
                const uint8_t *e = t.data() + at, *text = e + 0x40;
                const uint8_t *end = std::find(text, e + n, uint8_t(0));
                if (end == text || end == e + n || static_cast<size_t>(end - text) > kMaxName)
                    ua::damaged("a file name");
                File f;
                f.size = sa_util::le32(e + 0x18);
                f.packed = sa_util::le32(e + 0x20);
                const uint64_t off = sa_util::le32(e + 0x1C);
                if (!f.packed || off + f.packed > l.dataSize || l.data + 4 + off + f.packed > in.size())
                    ua::damaged("a file lies outside of it");
                f.offset = l.data + 4 + off;
                at += n;
                if (*text == '#' || *text == '%')
                {
                    if (windowsFiles)
                        ++*windowsFiles;
                    continue;
                }
                std::string name;
                for (const uint8_t *c = text; c != end; ++c)
                    sa_util::appendUtf8(name, core::modmeta::cp1252(*c));
                if (!safePath(name, f.rel))
                    return "unsafe path in the installer (" + name.substr(0, 60) + "): refused";
                if (seen.insert(sa_util::lower(f.rel)).second)
                    out.push_back(std::move(f));
            }
            return {};
        }

        // what the decoders throw, as a text
        template <class Work> std::string refusalOf(const Work &work)
        {
            try
            {
                return work();
            }
            catch (const ua::Failure &e)
            {
                return core::modinstall::unpackProblem({e.code, e.text});
            }
        }
    }

    bool isInstaller(const fs::path &exe)
    {
        bool yes = false;
        refusalOf([&] {
            ua::File in;
            Layout l;
            yes = in.open(exe) && findBlocks(in, l);
            return std::string();
        });
        return yes;
    }

    std::string readTable(const fs::path &exe, std::vector<File> &out, size_t *windowsFiles)
    {
        out.clear();
        return refusalOf([&]() -> std::string {
            ua::File in;
            return in.open(exe) ? readFileList(in, out, windowsFiles) : "cannot read the installer";
        });
    }

    std::string unpack(const fs::path &exe, const fs::path &dest, const std::vector<File> &files, const Piece &piece)
    {
        return refusalOf([&]() -> std::string {
            ua::File in;
            if (!in.open(exe))
                return "cannot read the installer";
            for (const File &f : files)
            {
                const fs::path to = dest / sa_util::pathOf(f.rel);
                std::error_code ec;
                fs::create_directories(to.parent_path(), ec);
                std::ofstream out(to, std::ios::binary | std::ios::trunc);
                const std::string noWrite = "cannot write " + f.rel + " (is the disk full?)";
                if (!out)
                    return noWrite;
                std::string stop;
                unpackStream(in, f.offset, f.packed, f.size, [&](const uint8_t *p, size_t n) {
                    stop = piece(f, p, n);
                    if (stop.empty() && !out.write(reinterpret_cast<const char *>(p), static_cast<std::streamsize>(n)))
                        stop = noWrite;
                    return stop.empty();
                });
                if (!stop.empty())
                    return stop;
                out.close();
                if (!out)
                    return noWrite;
                if (stop = piece(f, nullptr, 0); !stop.empty())
                    return stop;
            }
            return {};
        });
    }
}
