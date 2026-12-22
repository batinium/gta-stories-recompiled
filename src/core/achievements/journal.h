// [sa] RetroAchievements, the unlock journal (docs/ACHIEVEMENTS.md "Offline"): an unlock that is not yet confirmed by the server is
// written to a small file the moment its award request starts, and removed when the server confirms it (or says the player already
// has it). A crash, a kill or a quit with no connection therefore loses nothing; the next signed-in start of the SAME user with the
// SAME game hash sends it again (sa_achievements_session.cpp), with the seconds since the unlock, through rcheevos' own request
// builder (Core::resendAward). Pure C++ (no rcheevos, no game): tests/achievements/net_check.cpp.
//
// What an entry holds: the achievement id, the game hash, the unlock time (UTC seconds), the user's LOGIN name and how often the
// server refused it. Never the token, never the password, never a request.
//
// The file (`journal.dat` in the achievements folder, beside settings.ini): text, one line per entry, a CRC at the end, written
// whole through a temporary file renamed over the old one (util/file_io.h writeFileAtomic), at most kMaxFileBytes and kMaxEntries
// (the oldest go first). A file that does not parse, has a wrong CRC or is too big is IGNORED (kept as journal.dat.bad, once) and
// the journal starts empty; it never stops the game.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <set>
#include <string>
#include <tuple>
#include <vector>

namespace core::ach
{
    struct JournalEntry
    {
        uint32_t id = 0;
        std::string hash, user;  // the game hash (32 hex digits) and the login name
        int64_t unlockedAt = 0;  // UTC seconds
        int refusals = 0;        // answers that were neither a confirmation nor "no answer"
    };

    class Journal
    {
    public:
        static constexpr size_t kMaxEntries = 200;
        static constexpr size_t kMaxFileBytes = 32u * 1024u;
        static constexpr int kGiveUpAfter = 5; // refusals

        explicit Journal(std::filesystem::path file);
        // Reads the file again (a start; a test). A damaged file leaves the journal empty and damaged() true.
        void load();
        bool damaged() const;
        const std::filesystem::path &file() const { return file_; }
        void setLog(std::function<void(const std::string &)> log) { log_ = std::move(log); } // one line per problem; never a name or a token

        // Adds the entry when (id, user, hash) is not there yet (an existing one keeps its time and refusals). Written at once.
        // false: refused (a name or hash that is not plain, id 0) or the write failed (the entry stays in memory).
        bool note(const JournalEntry &entry);
        // The server has it (confirmed, or "already unlocked"): removes the entry. true when one was removed.
        bool confirm(uint32_t id, const std::string &user, const std::string &hash);
        // The server answered and did not take it. Counts a refusal; at kGiveUpAfter the entry is removed and counted in gaveUp().
        // Returns true when it was given up.
        bool refused(uint32_t id, const std::string &user, const std::string &hash);

        std::vector<JournalEntry> pending(const std::string &user, const std::string &hash) const; // oldest first
        size_t count(const std::string &user, const std::string &hash) const;
        size_t total() const;
        // Entries given up since this object was made (the visible note), and the last one's id.
        uint32_t gaveUp() const;
        uint32_t lastGaveUpId() const;
        void clearGaveUp();
        uint64_t version() const; // counts every change (the session refreshes its list when it moves)
        bool anyInFlight() const;

        // in this process: a request for the entry is on its way (the resend does not start a second one); not persisted
        void setInFlight(uint32_t id, const std::string &user, const std::string &hash, bool on);
        bool inFlight(uint32_t id, const std::string &user, const std::string &hash) const;

        // the plain-name rule for the user and the hash (and so for the file's fields)
        static bool plainUser(const std::string &user);
        static bool plainHash(const std::string &hash);

    private:
        bool writeLocked();
        void say(const std::string &line) const;
        using Key = std::tuple<uint32_t, std::string, std::string>;
        std::filesystem::path file_;
        mutable std::mutex mutex_;
        std::vector<JournalEntry> entries_;
        std::set<Key> inFlight_;
        bool damaged_ = false;
        uint64_t version_ = 0;
        uint32_t gaveUp_ = 0, lastGaveUp_ = 0;
        std::function<void(const std::string &)> log_;
    };
}
