// [sa] Vote to kick: the host's side of it (docs/MULTIPLAYER.md "Who may join"). Any player can ask the others to send somebody out. Plain rules and no
// network: the questions and answers travel as events (kEventVote), which the session (net/session.cpp) seals and whose sender it
// checks, so a vote cannot be cast for somebody else. Players are known here by a number that stays theirs when they leave and come back.
#pragma once

#include "net/protocol.h"

#include <cstdint>
#include <map>

namespace sa_net
{
    inline constexpr double kVoteMs = 30000.0, kVoteAgainMs = 120000.0, kVoteTargetMs = 300000.0, kVotedOutMs = 300000.0;

    class Ballot
    {
    public:
        enum class Answer : uint8_t { Ok = 0, Running, TooFew, NotHim, TooSoon, Spared, Count }; // why a vote does not start
        enum class End : uint8_t { None = 0, Kicked, Stays };
        using Players = uint64_t[kMaxPlayers]; // seat -> the player's number, 0: an empty seat. The host has one too

        Answer start(int by, int target, const Players &who, double now)
        {
            if (by < 0 || by >= kMaxPlayers || target <= 0 || target >= kMaxPlayers || by == target || !who[by] || !who[target]) // seat 0: the game is the host's
                return Answer::NotHim;
            if (m_id)
                return Answer::Running;
            int there = 0;
            for (uint64_t w : who)
                there += w != 0;
            if (there < 3)
                return Answer::TooFew;
            forgetOld(now);
            if (m_starters.count(who[by]))
                return Answer::TooSoon;
            if (m_spared.count(who[target]))
                return Answer::Spared;
            m_starters[who[by]] = now + kVoteAgainMs;
            m_id = ++m_last ? m_last : ++m_last;
            m_by = by, m_target = target, m_targetWho = who[target], m_until = now + kVoteMs, m_voters = there - 1;
            for (int p = 0; p < kMaxPlayers; ++p)
                m_who[p] = p == target ? 0 : who[p], m_said[p] = Nothing;
            m_said[by] = Yes;
            return Answer::Ok;
        }
        // false: it does not count (another vote, the one it is about, somebody who came later, a second answer)
        bool say(int from, uint32_t id, bool yes, const Players &who)
        {
            if (!m_id || id != m_id || from < 0 || from >= kMaxPlayers || !m_who[from] || m_who[from] != who[from] || m_said[from] != Nothing)
                return false;
            m_said[from] = yes ? Yes : No;
            return true;
        }
        // Over? More than half of everybody but the one it is about, as many as there were at the start: who leaves or says nothing is no yes.
        End look(const Players &who, double now)
        {
            if (!m_id)
                return End::None;
            int yes = 0, open = 0;
            for (int p = 0; p < kMaxPlayers; ++p)
                if (m_who[p] && m_who[p] == who[p])
                    yes += m_said[p] == Yes, open += m_said[p] == Nothing;
            const bool there = who[m_target] == m_targetWho;
            if (there && yes * 2 > m_voters)
                return m_id = 0, End::Kicked;
            if (there && now < m_until && (yes + open) * 2 > m_voters)
                return End::None;
            if (m_spared.size() < kMostKept)
                m_spared[m_targetWho] = now + kVoteTargetMs;
            return m_id = 0, End::Stays;
        }
        uint32_t running() const { return m_id; } // 0: none
        int by() const { return m_by; }
        int target() const { return m_target; } // also of the one that has just ended
        double leftMs(double now) const { return m_id && m_until > now ? m_until - now : 0; }

    private:
        enum Said : uint8_t { Nothing, Yes, No };
        static constexpr size_t kMostKept = 64;
        void forgetOld(double now)
        {
            for (auto *list : {&m_starters, &m_spared})
                for (auto it = list->begin(); it != list->end();)
                    it = it->second <= now ? list->erase(it) : std::next(it);
        }
        uint32_t m_id = 0, m_last = 0;
        int m_by = 0, m_target = 0, m_voters = 0;
        uint64_t m_targetWho = 0, m_who[kMaxPlayers] = {};
        Said m_said[kMaxPlayers] = {};
        double m_until = 0;
        std::map<uint64_t, double> m_starters, m_spared; // until when
    };

    // what travels, four whole numbers. From a guest: Start (seat), Say (vote, 1 yes / 0 no). From the host: Runs (vote, seat, by, seconds left),
    // Over (vote, seat, Ballot::End), Refused (Ballot::Answer)
    struct VoteWord
    {
        enum Kind : uint32_t { Start = 1, Say, Runs, Over, Refused } kind = Start;
        uint32_t a = 0, b = 0, c = 0, d = 0; // in the order above
    };
    inline ModEvent voteEvent(uint8_t to, const VoteWord &v)
    {
        ModEvent e;
        e.to = to, e.id = kEventVote, e.count = 5, e.whole = 31;
        e.value[0] = v.kind, e.value[1] = v.a, e.value[2] = v.b, e.value[3] = v.c, e.value[4] = v.d;
        return e;
    }
    // false: not a word this side may get from that player, or a number that cannot be
    inline bool readVote(const ModEvent &e, bool host, VoteWord &out)
    {
        if (e.count != 5 || e.whole != 31 || (host ? e.from == 0 : e.from != 0) || e.from >= kMaxPlayers)
            return false;
        out = {static_cast<VoteWord::Kind>(e.value[0]), e.value[1], e.value[2], e.value[3], e.value[4]};
        constexpr uint32_t seats = kMaxPlayers;
        switch (e.value[0])
        {
        case VoteWord::Start: return host && out.a > 0 && out.a < seats && !out.b && !out.c && !out.d;
        case VoteWord::Say: return host && out.a && out.b <= 1 && !out.c && !out.d;
        case VoteWord::Runs: return !host && out.a && out.b > 0 && out.b < seats && out.c < seats && out.c != out.b && out.d <= static_cast<uint32_t>(kVoteMs / 1000);
        case VoteWord::Over: return !host && out.a && out.b > 0 && out.b < seats && out.c > 0 && out.c <= static_cast<uint32_t>(Ballot::End::Stays) && !out.d;
        case VoteWord::Refused: return !host && out.a > 0 && out.a < static_cast<uint32_t>(Ballot::Answer::Count) && !out.b && !out.c && !out.d;
        default: return false;
        }
    }
}
