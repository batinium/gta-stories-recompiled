// [sa] RetroAchievements: the achievements of our game as a READ-ONLY list (docs/ACHIEVEMENTS.md "The launcher's page"), for a screen
// that must not look like a game being played: the launcher's Achievements page.
//
// Opening the page must NOT start a session on the server (that would show the player as "playing"), so rc_client is not used and
// `startsession` / `ping` are never sent. Three calls that only read, with the sign-in token, for the disc hash we support:
//   login2        (by token)   the score and the display name; an expired token shows up here ("sign in again")
//   achievementsets (m = hash) the set: titles, descriptions, points, badges, types, rarity
//   unlocks       (g = game, h = 0)  the ids the player has unlocked CASUAL (no hardcore list is ever asked for)
// The unlock DATE is not part of any of them (only `startsession` and the web API's key-based calls carry it): it is "unknown" here.
// The last answers are kept in <dir>/catalog/ (the two answers as the server sent them + meta.ini: when, the user, the score; no
// token, no password) and shown offline. A refresh is not made more often than kMinRefreshSeconds. Nothing is sent while the
// setting is off or nobody is signed in.
//
// Every text of a website goes through ui::achcard::sanitizeText (src/ui/achievement_card_core.h) before anybody sees it: ONE sanitiser
// for the launcher's page, the game's cards and the game's list. The ordering and the header text are shared too (orderForList,
// totals, kHeaderFormat), so the launcher and the in-game page say and sort the same way.
// Threads: every method on ONE thread (the UI's), except the token read, which a short-lived worker does (a Secret Service can be slow).
#pragma once

#include "core/achievements/account.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace core::ach
{
    inline constexpr int64_t kMinRefreshSeconds = 180; // "not more often than every few minutes"
    inline constexpr size_t kMaxCatalogEntries = 1000; // a set bigger than that is cut (the server's own sets are a few hundred at most)
    inline constexpr size_t kMaxCatalogTitle = 160, kMaxCatalogDescription = 400; // = achcard::kMaxTitleBytes / kMaxDescriptionBytes

    struct CatalogEntry
    {
        uint32_t id = 0;
        std::string title, description; // sanitised
        uint32_t points = 0;
        std::string badgeUrl, badgeLockedUrl;
        int type = 0;          // RC_ACHIEVEMENT_TYPE_*: 0 standard, 1 missable, 2 progression, 3 win
        float rarity = 0.0f;   // percent of players who have it (0: not said)
        bool unlocked = false; // casual unlock, as the server knows it
        int64_t unlockTime = 0; // UTC seconds; 0 = not known (this read does not carry it)
        uint32_t order = 0;    // the server's own order (0, 1, 2 ...), the tie-break of every sort
    };

    struct CatalogTotals
    {
        uint32_t unlocked = 0, total = 0, points = 0, pointsTotal = 0;
    };
    CatalogTotals totals(const std::vector<CatalogEntry> &entries);
    // The header both pages show, English text and the arguments {0} unlocked, {1} total, {2} points earned, {3} points in all. A screen
    // with translations looks the English text up (the launcher's tr()) and puts the four numbers in; the game's list uses headerText.
    inline constexpr const char *kHeaderFormat = "{0} of {1} unlocked, {2} of {3} points, casual";
    std::string headerText(const CatalogTotals &t);
    std::string headerText(uint32_t unlocked, uint32_t total, uint32_t points, uint32_t pointsTotal);
    // The sort rank of a row: 0 almost there (only a game session knows), 1 locked, 2 unlocked.
    int listRank(bool unlocked, bool almostThere);
    // The order of the list, the same everywhere: locked first, in the server's own order; then the unlocked ones in the server's order
    // (the in-game page's order, which also has "almost there" first: it knows the progress).
    void orderForList(std::vector<CatalogEntry> &entries);
    enum class Filter { All, Locked, Unlocked };
    bool passes(const CatalogEntry &e, Filter f);

    struct CatalogData
    {
        bool valid = false;            // there is a list (fetched now or kept from before)
        std::string user;              // whose unlocks they are
        uint32_t gameId = 0;
        std::string gameTitle;         // sanitised
        uint32_t score = 0;            // the player's casual score, 0 = not known
        int64_t fetchedAt = 0;         // UTC seconds of the answers (the cache's too)
        std::vector<CatalogEntry> entries; // already in orderForList order
        CatalogTotals totals;
    };

    // Reading the two answers: `setsBody` / `unlocksBody` as the server sent them. false when the sets answer is not a good one.
    bool parseCatalog(const std::string &setsBody, const std::string &unlocksBody, CatalogData &out, Failure *why = nullptr);

    class Catalog
    {
    public:
        struct Options
        {
            std::filesystem::path dir;   // the achievements folder (<dir>/catalog/ is made)
            Account *account = nullptr;  // borrowed; must outlive the Catalog
            std::string hash;            // what RetroAchievements knows the disc by (session.h ps2GameHash)
            std::function<int64_t()> clock; // UTC seconds (tests); empty: the system's
        };
        explicit Catalog(Options options);
        ~Catalog();
        Catalog(const Catalog &) = delete;
        Catalog &operator=(const Catalog &) = delete;

        // Reads the kept answers when they are this user's. Cheap; no network.
        void loadCache();
        // A refresh: false (and nothing sent) when the setting is off, nobody is signed in, one is running, or the last answer is newer than
        // kMinRefreshSeconds (unless `force`, which only a test uses).
        bool start(bool force = false);
        // The next step of a running refresh (call every frame; the answers themselves arrive through Account::poll()).
        void tick();
        bool loading() const { return loading_; }
        bool due() const; // a refresh would be made now
        int64_t secondsUntilDue() const; // 0 when due
        const CatalogData &data() const { return data_; }
        Failure failure() const { return failure_; } // why the last refresh did not work (None after a good one)
        // The cache and the list go (a sign-out, another user): the kept answers are deleted.
        void clear();
        uint64_t requestsSent() const { return sent_; }
        int64_t now() const;

    private:
        struct Shared;
        void send(const std::string &api);
        void finish(Failure f);
        void onLogin(int status, const std::string &body);
        void onSets(int status, const std::string &body);
        void onUnlocks(int status, const std::string &body);
        void writeCache(const std::string &sets, const std::string &unlocks);

        Options opt_;
        CatalogData data_;
        Failure failure_ = Failure::None;
        bool loading_ = false, called_ = false;
        uint32_t pendingGameId_ = 0;
        uint64_t sent_ = 0, generation_ = 0;
        Credentials creds_;         // held for the three calls of one refresh, wiped at the end
        std::string setsBody_;      // the sets answer, kept until the unlocks answer has come
        uint32_t score_ = 0;
        std::shared_ptr<Shared> shared_;
    };
}
