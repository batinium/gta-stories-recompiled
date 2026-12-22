// [sa] The built-in .7z / .rar reader: see unarc.h. This file reads the two containers (the list of files, where their bytes are)
// and drives the decoders of unarc_codecs.h, unarc_ppmd.h and unarc_rar.h.
#include "util/unarc.h"

#include "util/crc32.h"
#include "util/str.h" // appendUtf8
#include "util/unarc_codecs.h"
#include "util/unarc_ppmd.h"
#include "util/unarc_rar.h"
#include "util/zip.h" // nameText: an old name that is not UTF-8

#include <map>
#include <new>

namespace sa_util::unarc
{
    namespace
    {
        constexpr uint8_t k7z[6] = {'7', 'z', 0xBC, 0xAF, 0x27, 0x1C};
        constexpr uint8_t kRar4[7] = {'R', 'a', 'r', '!', 0x1A, 0x07, 0x00};
        constexpr uint8_t kRar5[8] = {'R', 'a', 'r', '!', 0x1A, 0x07, 0x01, 0x00};
        constexpr uint64_t kMaxHeader = 64u << 20; // the list of files of a .7z, unpacked
        // The fuzz run (tests/unarc/unarc_fuzz.cpp) lets wrong header checksums pass, so that changed headers get read at all.
#if defined(SA_UNARC_FUZZ)
        constexpr bool kTrust = true;
#else
        constexpr bool kTrust = false;
#endif
        constexpr const char *kPassword = "the archive is protected with a password";
        constexpr const char *kParts = "this is one part of an archive that was split into several files";

        // a header in memory, read from the front; past its end: damaged
        class Cursor
        {
        public:
            Cursor(const uint8_t *p, size_t n) : m_p(p), m_end(p + n) {}
            size_t left() const { return static_cast<size_t>(m_end - m_p); }
            const uint8_t *take(uint64_t n)
            {
                if (n > left())
                    damaged("its list of files ends too early");
                const uint8_t *p = m_p;
                m_p += n;
                return p;
            }
            uint8_t u8() { return *take(1); }
            uint16_t u16() { return le16(take(2)); }
            uint32_t u32() { return le32(take(4)); }
            uint64_t u64() { return le64(take(8)); }
            uint64_t vint() // RAR 5: 7 bits a byte, lowest first
            {
                uint64_t v = 0;
                for (unsigned shift = 0; shift < 64; shift += 7)
                {
                    const uint8_t b = u8();
                    v |= uint64_t(b & 0x7F) << shift;
                    if (!(b & 0x80))
                        return v;
                }
                damaged("a bad number");
            }
            uint64_t number() // 7z: the first byte's leading ones say how many bytes follow
            {
                const uint8_t first = u8();
                uint64_t v = 0;
                uint8_t mask = 0x80;
                for (unsigned i = 0; i < 8; ++i, mask >>= 1)
                {
                    if (!(first & mask))
                        return v | (uint64_t(first & (mask - 1)) << (8 * i));
                    v |= uint64_t(u8()) << (8 * i);
                }
                return v;
            }
            // a count of things of which each takes at least a bit of what is left
            size_t count(uint64_t most)
            {
                const uint64_t n = number();
                if (n > most)
                    damaged("a bad number");
                return static_cast<size_t>(n);
            }

        private:
            const uint8_t *m_p, *m_end;
        };

        void addUtf16(std::string &out, uint16_t unit, uint32_t &high)
        {
            if (unit >= 0xDC00 && unit < 0xE000 && high)
            {
                appendUtf8(out, 0x10000 + ((high - 0xD800) << 10) + (unit - 0xDC00u));
                high = 0;
                return;
            }
            if (high)
                appendUtf8(out, 0xFFFD);
            high = unit >= 0xD800 && unit < 0xDC00 ? unit : 0;
            if (!high)
                appendUtf8(out, unit >= 0xDC00 && unit < 0xE000 ? 0xFFFD : unit);
        }
    }

    class Reader
    {
    public:
        explicit Reader(const Options &o) : options(o) {}
        virtual ~Reader() = default;
        virtual void list() = 0;
        virtual void extract(const Archive::Sink &sink, const std::vector<char> &want) = 0;

        File file;
        Options options;
        std::vector<Entry> entries;

    protected:
        void checkCount(uint64_t n) const
        {
            if (n > options.maxEntries)
                throw Failure{Code::TooMany, "the archive has more than " + std::to_string(options.maxEntries) + " entries"};
        }
        // Hands the bytes of one entry on, and checks them at its end
        class Out
        {
        public:
            Out(const Archive::Sink &sink, const Entry &e, size_t index, bool wanted) : m_sink(sink), m_entry(e), m_index(index), m_wanted(wanted) {}
            void write(const uint8_t *p, size_t n)
            {
                if (!m_wanted ? m_sink.busy && !m_sink.busy() : !m_sink.data(m_index, p, n))
                    throw Failure{Code::Stopped, "stopped"};
                if (m_wanted && m_entry.hasCrc)
                    m_crc = crc32(p, n, m_crc);
            }
            void done()
            {
                if (!m_wanted)
                    return;
                if (!kTrust && m_entry.hasCrc && m_crc != m_entry.crc)
                    damaged("wrong checksum");
                if (!m_sink.done(m_index))
                    throw Failure{Code::Stopped, "stopped"};
            }

        private:
            const Archive::Sink &m_sink;
            const Entry &m_entry;
            size_t m_index;
            bool m_wanted;
            uint32_t m_crc = 0;
        };
        static void pump(Source &src, uint64_t n, Out &out, std::vector<uint8_t> &buf)
        {
            buf.resize(1 << 16);
            while (n)
            {
                const size_t k = src.read(buf.data(), static_cast<size_t>(std::min<uint64_t>(n, buf.size())));
                if (!k)
                    damaged("it ends too early");
                out.write(buf.data(), k);
                n -= k;
            }
        }
    };

    namespace
    {
        // ---- 7z ----
        class SevenZip final : public Reader
        {
        public:
            using Reader::Reader;
            void list() override
            {
                uint8_t head[32];
                file.readAt(0, head, 32);
                if (std::memcmp(head, k7z, 6) != 0)
                    damaged("not a .7z");
                const uint64_t at = le64(head + 12), size = le64(head + 20);
                if (!kTrust && crc32(head + 12, 20) != le32(head + 8))
                    damaged("its start is wrong");
                if (!size)
                    return; // an empty archive
                if (at > file.size() - 32 || size > file.size() - 32 - at)
                    damaged("the end of the file is missing");
                if (size > kMaxHeader)
                    damaged("its list of files is too long");
                std::vector<uint8_t> h(static_cast<size_t>(size));
                file.readAt(32 + at, h.data(), h.size());
                uint32_t crc = le32(head + 28);
                for (int depth = 0;; ++depth)
                {
                    if (!kTrust && crc32(h.data(), h.size()) != crc)
                        damaged("its list of files is wrong");
                    Cursor c(h.data(), h.size());
                    const uint64_t id = c.number();
                    if (id == kHeader)
                        return header(c);
                    if (id != kEncodedHeader || depth == 4)
                        damaged("its list of files is wrong");
                    Streams s;
                    streams(c, s);
                    if (s.folders.size() != 1 || s.folders[0].unpackSize() > kMaxHeader || !s.folders[0].hasCrc)
                        damaged("its list of files is wrong");
                    crc = s.folders[0].crc;
                    const uint64_t n = s.folders[0].unpackSize();
                    std::vector<uint8_t> next(static_cast<size_t>(n));
                    Chain chain(*this, s, 0);
                    chain.out->read(next.data(), next.size());
                    h.swap(next);
                }
            }
            void extract(const Archive::Sink &sink, const std::vector<char> &want) override
            {
                std::vector<uint8_t> buf;
                for (size_t i = 0; i < entries.size(); ++i)
                    if (want[i] && m_folderOf[i] == kNone)
                        Out(sink, entries[i], i, true).done();
                for (size_t i = 0; i < entries.size();)
                {
                    const size_t f = m_folderOf[i];
                    if (f == kNone)
                    {
                        ++i;
                        continue;
                    }
                    size_t end = i, last = kNone; // the folder's files; what comes after the last one needed is not unpacked
                    for (; end < entries.size() && (m_folderOf[end] == f || m_folderOf[end] == kNone); ++end)
                        if (want[end] && m_folderOf[end] == f)
                            last = end;
                    if (last != kNone)
                    {
                        Chain chain(*this, m_streams, f);
                        for (size_t k = i; k <= last; ++k)
                            if (m_folderOf[k] == f)
                            {
                                Out out(sink, entries[k], k, want[k] != 0);
                                pump(*chain.out, entries[k].size, out, buf);
                                out.done();
                            }
                    }
                    i = end;
                }
            }

        private:
            static constexpr size_t kNone = ~size_t(0);
            enum : uint64_t
            {
                kEnd, kHeader, kArchiveProperties, kAdditional, kMain, kFiles, kPackInfo, kUnpackInfo, kSubStreams, kSize, kCrc, kFolder,
                kCodersUnpackSize, kNumUnpackStream, kEmptyStream, kEmptyFile, kAnti, kNames, kCTime, kATime, kMTime, kAttributes, kComment, kEncodedHeader
            };
            struct Coder
            {
                uint64_t id = 0;
                size_t in = 1, out = 1;
                std::vector<uint8_t> props;
            };
            struct Folder
            {
                std::vector<Coder> coders;
                std::vector<std::pair<size_t, size_t>> bonds; // a coder's input <- a coder's output
                std::vector<size_t> packed;                   // the inputs that are streams of the file
                std::vector<uint64_t> sizes;                  // of each output
                size_t firstPack = 0;
                bool hasCrc = false;
                uint32_t crc = 0;
                size_t mainOut() const
                {
                    for (size_t o = 0; o < sizes.size(); ++o)
                        if (std::none_of(bonds.begin(), bonds.end(), [&](const auto &b) { return b.second == o; }))
                            return o;
                    damaged("a bad coder list");
                }
                uint64_t unpackSize() const { return sizes[mainOut()]; }
            };
            struct Streams
            {
                std::vector<uint64_t> packAt, packSize;
                std::vector<Folder> folders;
                // the files in the folders, in order
                struct Part
                {
                    size_t folder;
                    uint64_t size;
                    bool hasCrc;
                    uint32_t crc;
                };
                std::vector<Part> parts;
            };
            Streams m_streams;
            std::vector<size_t> m_folderOf;

            static std::vector<bool> bits(Cursor &c, size_t n)
            {
                std::vector<bool> v(n);
                uint8_t b = 0, mask = 0;
                for (size_t i = 0; i < n; ++i)
                {
                    if (!mask)
                    {
                        b = c.u8();
                        mask = 0x80;
                    }
                    v[i] = (b & mask) != 0;
                    mask >>= 1;
                }
                return v;
            }
            static std::vector<bool> bitsOrAll(Cursor &c, size_t n) { return c.u8() ? std::vector<bool>(n, true) : bits(c, n); }

            void streams(Cursor &c, Streams &s)
            {
                uint64_t id = c.number();
                if (id == kPackInfo)
                {
                    uint64_t at = c.number();
                    const size_t n = c.count(c.left());
                    if (at > file.size() - 32)
                        damaged("a bad place");
                    at += 32;
                    for (id = c.number(); id != kEnd; id = c.number())
                        if (id == kSize)
                            for (size_t i = 0; i < n; ++i)
                            {
                                const uint64_t size = c.number();
                                if (at > file.size() || size > file.size() - at)
                                    damaged("the end of the file is missing");
                                s.packAt.push_back(at);
                                s.packSize.push_back(size);
                                at += size;
                            }
                        else if (id == kCrc)
                        {
                            const std::vector<bool> has = bitsOrAll(c, n);
                            c.take(4 * static_cast<uint64_t>(std::count(has.begin(), has.end(), true)));
                        }
                        else
                            damaged("its list of files is wrong");
                    if (s.packAt.size() != n)
                        damaged("its list of files is wrong");
                    id = c.number();
                }
                if (id == kUnpackInfo)
                {
                    if (c.number() != kFolder)
                        damaged("its list of files is wrong");
                    const size_t n = c.count(c.left());
                    if (c.u8())
                        unsupported("this kind of .7z cannot be unpacked here"); // the list lies elsewhere: no packer does it
                    size_t pack = 0;
                    for (size_t i = 0; i < n; ++i)
                    {
                        Folder f = folder(c);
                        f.firstPack = pack;
                        pack += f.packed.size();
                        s.folders.push_back(std::move(f));
                    }
                    if (pack > s.packAt.size() || c.number() != kCodersUnpackSize)
                        damaged("its list of files is wrong");
                    for (Folder &f : s.folders)
                        for (uint64_t &size : f.sizes)
                            size = c.number();
                    for (id = c.number(); id != kEnd; id = c.number())
                    {
                        if (id != kCrc)
                            damaged("its list of files is wrong");
                        const std::vector<bool> has = bitsOrAll(c, n);
                        for (size_t i = 0; i < n; ++i)
                            if ((s.folders[i].hasCrc = has[i]))
                                s.folders[i].crc = c.u32();
                    }
                    id = c.number();
                }
                std::vector<size_t> inFolder(s.folders.size(), 1);
                uint64_t total = s.folders.size();
                const bool sub = id == kSubStreams;
                if (sub)
                {
                    id = c.number();
                    if (id == kNumUnpackStream)
                    {
                        total = 0;
                        for (size_t &n : inFolder)
                        {
                            const uint64_t v = c.number();
                            if (v > c.left() + 1) // each but the last has its size in the list
                                damaged("a bad number");
                            checkCount(total += v);
                            n = static_cast<size_t>(v);
                        }
                        id = c.number();
                    }
                }
                for (size_t i = 0; i < s.folders.size(); ++i)
                {
                    const Folder &f = s.folders[i];
                    uint64_t left = f.unpackSize();
                    for (size_t k = 0; k < inFolder[i]; ++k)
                    {
                        uint64_t size = left;
                        if (k + 1 < inFolder[i])
                        {
                            if (id != kSize)
                                damaged("its list of files is wrong");
                            size = c.number();
                            if (size > left)
                                damaged("its list of files is wrong");
                        }
                        left -= size;
                        const bool whole = inFolder[i] == 1 && f.hasCrc;
                        s.parts.push_back({i, size, whole, whole ? f.crc : 0});
                    }
                }
                if (sub)
                {
                    if (id == kSize)
                        id = c.number();
                    for (; id != kEnd; id = c.number())
                    {
                        if (id != kCrc)
                            damaged("its list of files is wrong");
                        const size_t unknown = static_cast<size_t>(std::count_if(s.parts.begin(), s.parts.end(), [](const auto &p) { return !p.hasCrc; }));
                        const std::vector<bool> has = bitsOrAll(c, unknown);
                        size_t k = 0;
                        for (Streams::Part &p : s.parts)
                            if (!p.hasCrc && has[k++])
                            {
                                p.hasCrc = true;
                                p.crc = c.u32();
                            }
                    }
                    id = c.number();
                }
                if (id != kEnd)
                    damaged("its list of files is wrong");
            }

            static Folder folder(Cursor &c)
            {
                Folder f;
                const size_t n = c.count(8);
                size_t ins = 0, outs = 0;
                for (size_t i = 0; i < n; ++i)
                {
                    Coder k;
                    const uint8_t flags = c.u8();
                    if ((flags & 0xC0) || (flags & 15) > 8)
                        damaged("a bad coder list");
                    for (const uint8_t *p = c.take(flags & 15), *e = p + (flags & 15); p < e; ++p)
                        k.id = (k.id << 8) | *p;
                    if (flags & 0x10)
                    {
                        k.in = c.count(8);
                        k.out = c.count(8);
                    }
                    if (flags & 0x20)
                    {
                        const uint64_t size = c.number();
                        const uint8_t *p = c.take(size);
                        k.props.assign(p, p + size);
                    }
                    ins += k.in;
                    outs += k.out;
                    f.coders.push_back(std::move(k));
                }
                if (!outs || ins + 1 < outs)
                    damaged("a bad coder list");
                for (size_t i = 0; i + 1 < outs; ++i)
                {
                    const size_t in = c.count(ins - 1), out = c.count(outs - 1);
                    for (const auto &b : f.bonds)
                        if (b.first == in || b.second == out)
                            damaged("a bad coder list");
                    f.bonds.emplace_back(in, out);
                }
                const size_t packed = ins + 1 - outs;
                for (size_t i = 0; packed == 1 && i < ins; ++i)
                    if (std::none_of(f.bonds.begin(), f.bonds.end(), [&](const auto &b) { return b.first == i; }))
                        f.packed.push_back(i);
                for (size_t i = 0; packed > 1 && i < packed; ++i)
                    f.packed.push_back(c.count(ins - 1));
                if (f.packed.size() != packed)
                    damaged("a bad coder list");
                f.sizes.assign(outs, 0);
                f.mainOut();
                return f;
            }

            // a folder's decoders, put together
            struct Chain
            {
                Chain(SevenZip &z, const Streams &s, size_t folder) : budget(z.options.maxMemory), m_zip(z), m_streams(s), m_folder(s.folders[folder])
                {
                    out = output(m_folder.mainOut(), 0);
                }
                Source *out = nullptr;
                Budget budget; // before the parts: they give their memory back to it

            private:
                template <class T, class... A> Source *keep(A &&...a)
                {
                    m_parts.push_back(std::make_unique<T>(std::forward<A>(a)...));
                    return m_parts.back().get();
                }
                Source *input(size_t i, unsigned depth)
                {
                    for (const auto &b : m_folder.bonds)
                        if (b.first == i)
                            return output(b.second, depth + 1);
                    for (size_t k = 0; k < m_folder.packed.size(); ++k)
                        if (m_folder.packed[k] == i)
                            return keep<Range>(m_zip.file, m_streams.packAt[m_folder.firstPack + k], m_streams.packSize[m_folder.firstPack + k]);
                    damaged("a bad coder list");
                }
                Source *output(size_t o, unsigned depth)
                {
                    if (depth > 8)
                        damaged("a bad coder list");
                    size_t firstIn = 0, firstOut = 0;
                    for (const Coder &c : m_folder.coders)
                    {
                        if (o >= firstOut && o < firstOut + c.out)
                            return keep<ExactSource>(*coder(c, firstIn, m_folder.sizes[o], depth), m_folder.sizes[o]);
                        firstIn += c.in;
                        firstOut += c.out;
                    }
                    damaged("a bad coder list");
                }
                Source *coder(const Coder &c, size_t in, uint64_t size, unsigned depth)
                {
                    if (c.id == 0x06F10701)
                        throw Failure{Code::Password, kPassword};
                    const bool four = c.id == 0x0303011B;
                    if (c.out != 1 || c.in != (four ? 4u : 1u))
                        unsupported("this .7z uses a method that cannot be unpacked here");
                    if (four)
                    {
                        Source *s[4];
                        for (size_t i = 0; i < 4; ++i)
                            s[i] = input(in + i, depth);
                        return keep<Bcj2Source>(*s[0], *s[1], *s[2], *s[3], size);
                    }
                    Source &src = *input(in, depth);
                    switch (c.id)
                    {
                    case 0x00: return &src;
                    case 0x030101: return keep<LzmaSource>(src, c.props, size, budget);
                    case 0x21: return keep<Lzma2Source>(src, c.props, size, budget);
                    case 0x030401: return keep<PpmdSource>(src, c.props, budget);
                    case 0x040108: return keep<DeflateSource>(src, false, size, budget);
                    case 0x040109: return keep<DeflateSource>(src, true, size, budget);
                    case 0x040202: return keep<Bzip2Source>(src, budget);
                    case 0x03:
                        if (c.props.size() != 1)
                            damaged("bad filter settings");
                        return keep<DeltaSource>(src, c.props[0] + 1u);
                    case 0x04: case 0x03030103: return branch(src, c, Branch::X86);
                    case 0x05: case 0x03030205: return branch(src, c, Branch::Ppc);
                    case 0x07: case 0x03030501: return branch(src, c, Branch::Arm);
                    case 0x08: case 0x03030701: return branch(src, c, Branch::ArmThumb);
                    case 0x09: case 0x03030805: return branch(src, c, Branch::Sparc);
                    case 0x0A: return branch(src, c, Branch::Arm64);
                    default: break;
                    }
                    unsupported((c.id >> 16) == 0x04F7
                                    ? "this .7z was made with a special version of 7-Zip (Zstandard, Brotli ...)"
                                    : "this .7z uses a method that cannot be unpacked here");
                }
                Source *branch(Source &src, const Coder &c, Branch kind)
                {
                    if (!c.props.empty()) // a start address: no packer sets one
                        unsupported("this .7z uses a method that cannot be unpacked here");
                    return keep<BranchSource>(src, kind);
                }
                SevenZip &m_zip;
                const Streams &m_streams;
                const Folder &m_folder;
                std::vector<std::unique_ptr<Source>> m_parts;
            };

            void header(Cursor &c)
            {
                uint64_t id = c.number();
                if (id == kArchiveProperties)
                {
                    while (c.number() != kEnd)
                        c.take(c.number());
                    id = c.number();
                }
                if (id == kAdditional)
                {
                    Streams unused;
                    streams(c, unused);
                    id = c.number();
                }
                if (id == kMain)
                {
                    streams(c, m_streams);
                    id = c.number();
                }
                for (const Folder &f : m_streams.folders) // said before anything is unpacked
                    for (const Coder &k : f.coders)
                        if (k.id == 0x06F10701)
                            throw Failure{Code::Password, kPassword};
                if (id == kEnd)
                    return;
                if (id != kFiles)
                    damaged("its list of files is wrong");
                const uint64_t count = c.count(c.left()); // each has a name in the list
                checkCount(count);
                const size_t n = static_cast<size_t>(count);
                entries.resize(n);
                std::vector<bool> noStream(n), emptyFile;
                size_t empties = 0;
                bool named = false;
                for (uint64_t type = c.number(); type != kEnd; type = c.number())
                {
                    const uint64_t size = c.number();
                    Cursor p(c.take(size), static_cast<size_t>(size));
                    if (type == kEmptyStream)
                    {
                        noStream = bits(p, n);
                        empties = static_cast<size_t>(std::count(noStream.begin(), noStream.end(), true));
                    }
                    else if (type == kEmptyFile)
                        emptyFile = bits(p, empties);
                    else if (type == kNames)
                    {
                        if (p.u8())
                            unsupported("this kind of .7z cannot be unpacked here");
                        for (Entry &e : entries)
                        {
                            uint32_t high = 0;
                            while (const uint16_t unit = p.u16())
                                addUtf16(e.name, unit, high);
                            if (high)
                                appendUtf8(e.name, 0xFFFD);
                        }
                        named = true;
                    }
                    else if (type == kAttributes)
                    {
                        const std::vector<bool> has = bitsOrAll(p, n);
                        if (p.u8())
                            unsupported("this kind of .7z cannot be unpacked here");
                        for (size_t i = 0; i < n; ++i)
                            if (has[i])
                            {
                                const uint32_t a = p.u32();
                                entries[i].link = (a & 0x400) || ((a & 0x8000) && ((a >> 16) & 0xF000) == 0xA000);
                            }
                    }
                }
                if (n && !named)
                    damaged("its list of files is wrong");
                m_folderOf.assign(n, kNone);
                size_t part = 0, empty = 0;
                for (size_t i = 0; i < n; ++i)
                {
                    if (noStream[i])
                    {
                        entries[i].folder = empty >= emptyFile.size() || !emptyFile[empty];
                        ++empty;
                        continue;
                    }
                    if (part >= m_streams.parts.size())
                        damaged("its list of files is wrong");
                    const Streams::Part &s = m_streams.parts[part++];
                    entries[i].size = s.size;
                    entries[i].hasCrc = s.hasCrc;
                    entries[i].crc = s.crc;
                    m_folderOf[i] = s.folder;
                }
            }
        };

        // ---- RAR ----
        class Rar final : public Reader
        {
        public:
            using Reader::Reader;
            void list() override
            {
                uint8_t sig[8] = {};
                file.readAt(0, sig, static_cast<size_t>(std::min<uint64_t>(8, file.size())));
                m_five = std::memcmp(sig, kRar5, 8) == 0;
                if (!m_five && std::memcmp(sig, kRar4, 7) != 0)
                {
                    if (std::memcmp(sig, kRar4, 6) == 0)
                        unsupported("this .rar was made by a newer WinRAR than is known here");
                    damaged("not a .rar");
                }
                m_five ? list5() : list4();
            }
            void extract(const Archive::Sink &sink, const std::vector<char> &want) override
            {
                std::vector<uint8_t> buf;
                for (size_t i = 0; i < entries.size();)
                {
                    // a run of files that go on from each other (one file when the archive is not solid); stored files and folders lie
                    // between them and take no part
                    size_t end = i, last = 0, packed = 0;
                    uint64_t window = 0, total = 0;
                    bool any = false;
                    for (; end < entries.size(); ++end)
                    {
                        const Item &it = m_items[end];
                        if (it.method && !it.solid && packed)
                            break;
                        if (want[end])
                        {
                            any = true;
                            last = end;
                        }
                        if (it.method)
                        {
                            ++packed;
                            window = std::max(window, it.window);
                            total += std::min<uint64_t>(entries[end].size, ~0ull - total);
                        }
                    }
                    if (any)
                    {
                        Budget budget(options.maxMemory);
                        std::unique_ptr<Rar3> three;
                        std::unique_ptr<Rar5> five;
                        bool goesOn = false;
                        // (a stored file after the last packed one that is needed must not make the rest unpack)
                        size_t lastPacked = i;
                        for (size_t k = i; k <= last; ++k)
                            if (want[k] && m_items[k].method)
                                lastPacked = k;
                        for (size_t k = i; k <= last; ++k)
                        {
                            const Item &it = m_items[k];
                            if (entries[k].folder || (!want[k] && (!it.method || k > lastPacked)))
                                continue;
                            Range src(file, it.at, it.packed);
                            Out out(sink, entries[k], k, want[k] != 0);
                            if (!it.method)
                            {
                                if (it.packed != entries[k].size)
                                    damaged("a bad size");
                                pump(src, it.packed, out, buf);
                            }
                            else if (it.packed || entries[k].size)
                            {
                                if (!it.known)
                                    unsupported(m_five ? "this .rar was made with settings only WinRAR 7 or newer can unpack (a dictionary over 4 GB)"
                                                       : "this .rar was made by a very old WinRAR (version 2 or older)");
                                const RarWrite write = [&](const uint8_t *p, size_t n) { out.write(p, n); };
                                if (m_five)
                                {
                                    if (!five)
                                        five = std::make_unique<Rar5>(std::min(window, total), budget);
                                    five->unpack(src, entries[k].size, goesOn, write);
                                }
                                else
                                {
                                    if (!three)
                                        three = std::make_unique<Rar3>(std::min(window, total), budget);
                                    three->unpack(src, entries[k].size, goesOn, write);
                                }
                                goesOn = true;
                            }
                            out.done();
                        }
                    }
                    i = end;
                }
            }

        private:
            struct Item
            {
                uint64_t at = 0, packed = 0, window = 0;
                bool method = false, solid = false, known = true; // method: packed, not only stored
            };
            bool m_five = false;
            std::vector<Item> m_items;

            void add(Entry &&e, const Item &it)
            {
                checkCount(entries.size() + 1);
                entries.push_back(std::move(e));
                m_items.push_back(it);
            }
            // where the next header is, past `packed` bytes at `at`
            uint64_t past(uint64_t at, uint64_t packed) const
            {
                if (at > file.size() || packed > file.size() - at)
                    damaged("the end of the file is missing");
                return at + packed;
            }

            void list4()
            {
                std::vector<uint8_t> h;
                for (uint64_t at = 7; at < file.size();)
                {
                    if (file.size() - at < 7)
                        return; // a few bytes behind the end
                    uint8_t head[7];
                    file.readAt(at, head, 7);
                    const uint8_t type = head[2];
                    const uint16_t flags = le16(head + 3), size = le16(head + 5);
                    if (size < 7 || type < 0x72 || type > 0x7B)
                        damaged("a bad header");
                    h.resize(size);
                    file.readAt(at, h.data(), size);
                    Cursor c(h.data() + 7, size - 7u);
                    at += size;
                    if (!kTrust && (type == 0x73 || type == 0x74) && (crc32(h.data() + 2, size - 2u) & 0xFFFF) != le16(h.data()))
                    {
                        // an old comment lies inside the main header and is not counted
                        if (type != 0x73 || !(flags & 2) || size < 13 || (crc32(h.data() + 2, 11) & 0xFFFF) != le16(h.data()))
                            damaged("a bad header");
                    }
                    if (type == 0x7B)
                        return;
                    if (type == 0x73)
                    {
                        if (flags & 0x80)
                            throw Failure{Code::Password, kPassword};
                        if (flags & 1)
                            throw Failure{Code::Parts, kParts};
                        continue;
                    }
                    if (type != 0x74)
                    {
                        const uint64_t extra = flags & 0x8000 ? c.u32() : 0;
                        at = past(at, extra);
                        continue;
                    }
                    if (flags & 3)
                        throw Failure{Code::Parts, kParts};
                    if (flags & 4)
                        throw Failure{Code::Password, kPassword};
                    Entry e;
                    Item it;
                    it.packed = c.u32();
                    e.size = c.u32();
                    const uint8_t host = c.u8();
                    e.crc = c.u32();
                    e.hasCrc = true;
                    c.u32(); // the time
                    const uint8_t version = c.u8(), method = c.u8();
                    const uint16_t nameSize = c.u16();
                    const uint32_t attributes = c.u32();
                    if (flags & 0x100)
                    {
                        it.packed |= uint64_t(c.u32()) << 32;
                        e.size |= uint64_t(c.u32()) << 32;
                    }
                    const uint8_t *name = c.take(nameSize);
                    e.name = flags & 0x200 ? unicodeName(name, nameSize) : zip::nameText(std::string(reinterpret_cast<const char *>(name), nameSize));
                    std::replace(e.name.begin(), e.name.end(), '\\', '/');
                    e.folder = (flags & 0xE0) == 0xE0;
                    e.link = host == 3 && (attributes & 0xF000) == 0xA000;
                    if (method < 0x30 || method > 0x35)
                        damaged("a bad header");
                    it.at = at;
                    it.method = method != 0x30 && !e.folder;
                    it.solid = (flags & 0x10) != 0;
                    it.known = version == 29 || version == 36;
                    it.window = 1u << 22;
                    at = past(at, it.packed);
                    add(std::move(e), it);
                }
            }
            // RAR 3's names: the old one, a zero byte, and how the Unicode one differs
            static std::string unicodeName(const uint8_t *p, size_t n)
            {
                const uint8_t *zero = std::find(p, p + n, uint8_t(0));
                const size_t plain = static_cast<size_t>(zero - p);
                if (plain == n) // none: it is UTF-8
                    return zip::nameText(std::string(reinterpret_cast<const char *>(p), n));
                Cursor c(zero + 1, n - plain - 1);
                std::string out;
                uint32_t pending = 0;
                size_t at = 0; // in the name
                uint8_t ops = 0;
                unsigned left = 0;
                if (!c.left())
                    return out;
                const uint16_t high = static_cast<uint16_t>(c.u8() << 8);
                while (c.left() && at < n)
                {
                    if (!left)
                    {
                        ops = c.u8();
                        left = 4;
                        if (!c.left())
                            break;
                    }
                    --left;
                    const unsigned op = ops >> 6;
                    ops = static_cast<uint8_t>(ops << 2);
                    if (op == 3)
                    {
                        const uint8_t count = c.u8();
                        const uint8_t fix = count & 0x80 ? c.u8() : 0;
                        for (unsigned k = (count & 0x7Fu) + 2; k && at < plain; --k, ++at)
                            addUtf16(out, count & 0x80 ? static_cast<uint16_t>(((p[at] + fix) & 0xFF) | high) : p[at], pending);
                        continue;
                    }
                    const uint16_t unit = op == 0 ? c.u8() : op == 1 ? static_cast<uint16_t>(c.u8() | high) : c.u16();
                    addUtf16(out, unit, pending);
                    ++at;
                }
                if (pending)
                    appendUtf8(out, 0xFFFD);
                return out;
            }

            void list5()
            {
                std::vector<uint8_t> h;
                for (uint64_t at = 8; at < file.size();)
                {
                    uint8_t head[7] = {};
                    const size_t have = static_cast<size_t>(std::min<uint64_t>(7, file.size() - at));
                    file.readAt(at, head, have);
                    Cursor s(head + 4, have > 4 ? have - 4 : 0);
                    const uint64_t size = s.vint();
                    const size_t sizeBytes = have - 4 - s.left();
                    if (!size || size > (2u << 20))
                        damaged("a bad header");
                    h.resize(sizeBytes + static_cast<size_t>(size));
                    file.readAt(at + 4, h.data(), h.size());
                    if (!kTrust && crc32(h.data(), h.size()) != le32(head))
                        damaged("a bad header");
                    at += 4 + h.size();
                    Cursor c(h.data() + sizeBytes, static_cast<size_t>(size));
                    const uint64_t type = c.vint(), flags = c.vint();
                    const uint64_t extraSize = flags & 1 ? c.vint() : 0, dataSize = flags & 2 ? c.vint() : 0;
                    if (extraSize > c.left())
                        damaged("a bad header");
                    if (type == 4)
                        throw Failure{Code::Password, kPassword};
                    if (type == 5)
                        return;
                    if (type == 1 && (c.vint() & 1))
                        throw Failure{Code::Parts, kParts};
                    const uint64_t dataAt = at;
                    at = past(at, dataSize);
                    if (type != 2)
                        continue;
                    if (flags & 0x18)
                        throw Failure{Code::Parts, kParts};
                    Cursor extra(h.data() + h.size() - extraSize, static_cast<size_t>(extraSize));
                    Entry e;
                    Item it;
                    const uint64_t fileFlags = c.vint();
                    e.size = c.vint();
                    if (fileFlags & 8)
                        unsupported("this .rar does not say how big its files are and cannot be unpacked here");
                    c.vint(); // attributes
                    if (fileFlags & 2)
                        c.u32(); // the time
                    if (fileFlags & 4)
                    {
                        e.crc = c.u32();
                        e.hasCrc = true;
                    }
                    const uint64_t info = c.vint();
                    c.vint(); // the system it was made on
                    const uint64_t nameSize = c.vint();
                    const uint8_t *name = c.take(nameSize);
                    e.name = zip::nameText(std::string(reinterpret_cast<const char *>(name), static_cast<size_t>(nameSize)));
                    e.folder = (fileFlags & 1) != 0;
                    while (extra.left())
                    {
                        const uint64_t n = extra.vint();
                        Cursor r(extra.take(n), static_cast<size_t>(n));
                        const uint64_t what = r.vint();
                        if (what == 1)
                            throw Failure{Code::Password, kPassword};
                        if (what == 5)
                            e.link = true;
                    }
                    const unsigned version = info & 0x3F, shift = (info >> 10) & (version ? 31 : 15);
                    it.at = dataAt;
                    it.packed = dataSize;
                    it.method = ((info >> 7) & 7) != 0 && !e.folder;
                    it.solid = (info & 0x40) != 0;
                    it.window = uint64_t(1u << 17) << shift;
                    if (version == 1)
                        it.window += it.window / 32 * ((info >> 15) & 31);
                    it.known = version == 0 || (version == 1 && (info & (1u << 20))); // WinRAR 7 with data RAR 5 could read
                    add(std::move(e), it);
                }
            }
        };

        // runs a step of the reader; what it throws becomes the answer
        template <class Step> Status caught(const Step &step)
        {
            try
            {
                step();
                return {};
            }
            catch (const Failure &f)
            {
                return {f.code, f.text};
            }
            catch (const std::bad_alloc &)
            {
                return {Code::Memory, "there is not enough memory to unpack it"};
            }
            catch (const std::length_error &)
            {
                return {Code::Memory, "there is not enough memory to unpack it"};
            }
        }
    }

    Archive::Archive() = default;
    Archive::~Archive() = default;

    bool Archive::isArchive(const std::filesystem::path &path)
    {
        std::ifstream in(path, std::ios::binary);
        uint8_t b[6] = {};
        in.read(reinterpret_cast<char *>(b), sizeof(b));
        return in.gcount() == 6 && (std::memcmp(b, k7z, 6) == 0 || std::memcmp(b, kRar4, 6) == 0);
    }

    Status Archive::open(const std::filesystem::path &path, const Options &options)
    {
        m_reader.reset();
        Status st = caught([&] {
            File probe;
            if (!probe.open(path))
                throw Failure{Code::Io, "the archive file cannot be read"};
            uint8_t b[2] = {};
            probe.readAt(0, b, 2);
            std::unique_ptr<Reader> r;
            if (b[0] == '7')
                r = std::make_unique<SevenZip>(options);
            else
                r = std::make_unique<Rar>(options);
            if (!r->file.open(path))
                throw Failure{Code::Io, "the archive file cannot be read"};
            r->list();
            m_reader = std::move(r);
        });
        if (st.code == Code::Damaged && path.extension() == ".001") // a .7z cut into pieces says nothing about it inside
            return {Code::Parts, kParts};
        return st;
    }

    const std::vector<Entry> &Archive::entries() const
    {
        static const std::vector<Entry> none;
        return m_reader ? m_reader->entries : none;
    }

    Status Archive::extract(const Sink &sink)
    {
        if (!m_reader)
            return {Code::Io, "no archive is open"};
        return caught([&] {
            std::vector<char> want(m_reader->entries.size());
            for (size_t i = 0; i < want.size(); ++i)
                want[i] = !m_reader->entries[i].folder && !m_reader->entries[i].link && sink.want(i);
            m_reader->extract(sink, want);
        });
    }
}
