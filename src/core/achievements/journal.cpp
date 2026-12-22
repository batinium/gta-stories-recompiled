// [sa] See core/achievements/journal.h and docs/ACHIEVEMENTS.md "Offline".
#include "core/achievements/journal.h"

#include "util/crc32.h"
#include "util/file_io.h"
#include "util/str.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <system_error>

namespace core::ach
{
    namespace
    {
        constexpr const char *kHeader = "SAACHJ 1";

        std::string crcText(const std::string &body)
        {
            char buf[16];
            std::snprintf(buf, sizeof buf, "%08x", sa_util::crc32(reinterpret_cast<const uint8_t *>(body.data()), body.size()));
            return buf;
        }
        bool wholeUnsigned(const std::string &s, unsigned long long &out)
        {
            if (s.empty() || s.size() > 19 || s.find_first_not_of("0123456789") != std::string::npos)
                return false;
            out = std::strtoull(s.c_str(), nullptr, 10);
            return true;
        }
    }

    bool Journal::plainUser(const std::string &user)
    {
        if (user.empty() || user.size() > 64)
            return false;
        return std::all_of(user.begin(), user.end(), [](char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '.' || c == '-';
        });
    }
    bool Journal::plainHash(const std::string &hash)
    {
        return hash.size() == 32 && std::all_of(hash.begin(), hash.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
    }

    Journal::Journal(std::filesystem::path file) : file_(std::move(file)) { load(); }

    void Journal::say(const std::string &line) const
    {
        if (log_)
            log_(line);
    }

    void Journal::load()
    {
        std::lock_guard<std::mutex> lk(mutex_);
        entries_.clear();
        damaged_ = false;
        std::error_code ec;
        if (!std::filesystem::exists(file_, ec))
            return;
        std::string text;
        const auto size = std::filesystem::file_size(file_, ec);
        bool ok = !ec && size <= kMaxFileBytes && sa_util::readFile(file_, text);
        std::vector<JournalEntry> read;
        if (ok)
        {
            // header line, entry lines, "C <crc of everything before this line>"
            const size_t crcAt = text.rfind("C ");
            ok = crcAt != std::string::npos && (crcAt == 0 || text[crcAt - 1] == '\n') && text.compare(0, std::char_traits<char>::length(kHeader), kHeader) == 0;
            if (ok)
            {
                std::string tail = text.substr(crcAt + 2);
                while (!tail.empty() && (tail.back() == '\n' || tail.back() == '\r'))
                    tail.pop_back();
                ok = tail == crcText(text.substr(0, crcAt));
            }
            if (ok)
            {
                bool first = true;
                for (const std::string &line : sa_util::splitParts(text.substr(0, crcAt), '\n'))
                {
                    if (first)
                    {
                        first = false;
                        continue;
                    }
                    if (line.empty())
                        continue;
                    const std::vector<std::string> f = sa_util::splitParts(line, ' ');
                    unsigned long long id = 0, at = 0, refusals = 0;
                    if (f.size() != 6 || f[0] != "E" || !wholeUnsigned(f[1], id) || !wholeUnsigned(f[2], at) || !wholeUnsigned(f[3], refusals) || id == 0 ||
                        id > 0xFFFFFFFFull || refusals > 1000 || !plainHash(f[4]) || !plainUser(f[5]))
                    {
                        ok = false;
                        break;
                    }
                    read.push_back(JournalEntry{static_cast<uint32_t>(id), f[4], f[5], static_cast<int64_t>(at), static_cast<int>(refusals)});
                }
                ok = ok && read.size() <= kMaxEntries;
            }
        }
        if (ok)
        {
            entries_ = std::move(read);
            return;
        }
        damaged_ = true;
        say("journal: the file is damaged and is ignored");
        std::filesystem::path bad = file_;
        bad += ".bad";
        std::filesystem::rename(file_, bad, ec); // once: the next write replaces the file
    }

    bool Journal::damaged() const
    {
        std::lock_guard<std::mutex> lk(mutex_);
        return damaged_;
    }

    uint64_t Journal::version() const
    {
        std::lock_guard<std::mutex> lk(mutex_);
        return version_;
    }
    bool Journal::anyInFlight() const
    {
        std::lock_guard<std::mutex> lk(mutex_);
        return !inFlight_.empty();
    }

    bool Journal::writeLocked()
    {
        ++version_;
        std::string body = std::string(kHeader) + "\n";
        for (const JournalEntry &e : entries_)
            body += "E " + std::to_string(e.id) + " " + std::to_string(e.unlockedAt) + " " + std::to_string(e.refusals) + " " + e.hash + " " + e.user + "\n";
        const std::string text = body + "C " + crcText(body) + "\n";
        if (text.size() > kMaxFileBytes) // cannot happen at kMaxEntries lines of this size; the file is never written too big
            return false;
        const bool ok = sa_util::writeFileAtomic(file_, text);
        if (!ok)
            say("journal: could not write the file");
        return ok;
    }

    bool Journal::note(const JournalEntry &entry)
    {
        if (entry.id == 0 || !plainHash(entry.hash) || !plainUser(entry.user) || entry.unlockedAt < 0)
            return false;
        std::lock_guard<std::mutex> lk(mutex_);
        for (const JournalEntry &e : entries_)
            if (e.id == entry.id && e.user == entry.user && e.hash == entry.hash)
                return true; // kept as it was: its first time and its refusals
        entries_.push_back(entry);
        while (entries_.size() > kMaxEntries)
            entries_.erase(entries_.begin()); // the oldest go first
        return writeLocked();
    }

    bool Journal::confirm(uint32_t id, const std::string &user, const std::string &hash)
    {
        std::lock_guard<std::mutex> lk(mutex_);
        const auto it = std::find_if(entries_.begin(), entries_.end(), [&](const JournalEntry &e) { return e.id == id && e.user == user && e.hash == hash; });
        if (it == entries_.end())
            return false;
        entries_.erase(it);
        writeLocked();
        return true;
    }

    bool Journal::refused(uint32_t id, const std::string &user, const std::string &hash)
    {
        std::lock_guard<std::mutex> lk(mutex_);
        const auto it = std::find_if(entries_.begin(), entries_.end(), [&](const JournalEntry &e) { return e.id == id && e.user == user && e.hash == hash; });
        if (it == entries_.end())
            return false;
        const bool giveUp = ++it->refusals >= kGiveUpAfter;
        if (giveUp)
        {
            entries_.erase(it);
            ++gaveUp_;
            lastGaveUp_ = id;
            say("journal: the server refused an unlock " + std::to_string(kGiveUpAfter) + " times; it is dropped");
        }
        writeLocked();
        return giveUp;
    }

    std::vector<JournalEntry> Journal::pending(const std::string &user, const std::string &hash) const
    {
        std::lock_guard<std::mutex> lk(mutex_);
        std::vector<JournalEntry> out;
        for (const JournalEntry &e : entries_)
            if (e.user == user && e.hash == hash)
                out.push_back(e);
        std::stable_sort(out.begin(), out.end(), [](const JournalEntry &a, const JournalEntry &b) { return a.unlockedAt < b.unlockedAt; });
        return out;
    }

    size_t Journal::count(const std::string &user, const std::string &hash) const { return pending(user, hash).size(); }

    size_t Journal::total() const
    {
        std::lock_guard<std::mutex> lk(mutex_);
        return entries_.size();
    }

    uint32_t Journal::gaveUp() const
    {
        std::lock_guard<std::mutex> lk(mutex_);
        return gaveUp_;
    }
    uint32_t Journal::lastGaveUpId() const
    {
        std::lock_guard<std::mutex> lk(mutex_);
        return lastGaveUp_;
    }
    void Journal::clearGaveUp()
    {
        std::lock_guard<std::mutex> lk(mutex_);
        gaveUp_ = 0;
    }

    void Journal::setInFlight(uint32_t id, const std::string &user, const std::string &hash, bool on)
    {
        std::lock_guard<std::mutex> lk(mutex_);
        if (on)
            inFlight_.insert(Key{id, user, hash});
        else
            inFlight_.erase(Key{id, user, hash});
    }
    bool Journal::inFlight(uint32_t id, const std::string &user, const std::string &hash) const
    {
        std::lock_guard<std::mutex> lk(mutex_);
        return inFlight_.count(Key{id, user, hash}) != 0;
    }
}
