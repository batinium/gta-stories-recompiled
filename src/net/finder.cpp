// [sa] See finder.h.
#include "net/finder.h"

#include "net/protocol.h"
#include "util/env.h"

#include <algorithm>
#include <random>

namespace sa_net
{
    uint16_t searchPort() { return static_cast<uint16_t>(sa_env::intClamped("SA_NET_FIND_PORT", kDefaultPort, 1, 65535 - kPorts)); }

    bool Finder::start()
    {
        stop();
        std::string why;
        if (!m_udp.anyPort(why))
            return false;
        m_udp.allowBroadcast();
        m_nonce = std::random_device{}();
        m_nextAsk = 0;
        return true;
    }

    void Finder::stop()
    {
        m_udp.close();
        m_games.clear();
    }

    void Finder::ask(double now)
    {
        Message m;
        m.type = Type::Look;
        m.nonce = m_nonce;
        const std::vector<uint8_t> d = encodeMessage(m);
        std::vector<uint32_t> to{0x7F000001u}; // another copy of the game on this computer
        m_own = ownNetworks();
#if !defined(SA_IOS)
        to.push_back(0xFFFFFFFFu);
#endif
        size_t asked = 0;
        for (const Network &n : m_own)
        {
            if (n.vpn || ++asked > 4)
                continue;
#if defined(SA_IOS)
            // iOS lets an app send to a whole network only with a permit from Apple: ask each address near its own instead
            for (uint32_t i = 1; i < 255; ++i)
                to.push_back((n.ip & 0xFFFFFF00u) | i);
#else
            to.push_back(n.everybody()); // systems with several networks send the one above to the first only
#endif
        }
        for (const uint32_t ip : to)
            for (int p = 0; p < kPorts; ++p)
                m_udp.send({ip, static_cast<uint16_t>(m_firstPort + p)}, d, now);
        for (const Address &a : m_extra)
            m_udp.send(a, d, now);
    }

    void Finder::poll(double now)
    {
        if (!looking())
            return;
        if (now >= m_nextAsk)
        {
            m_nextAsk = now + kAskEveryMs;
            ask(now);
        }
        uint8_t buf[kMaxBytes];
        Address from;
        for (int i = 0; i < 256; ++i)
        {
            const int n = m_udp.receive(buf, sizeof buf, from);
            if (n < 0)
                break;
            Message m;
            if (decodeMessage(buf, static_cast<size_t>(n), m) != Decoded::Ok || m.type != Type::Here || m.nonce != m_nonce)
                continue;
            FoundGame g{from, m.names[0], m.players, m.maxPlayers, m.gameVersion == m_gameVersion, m.code, now};
            const auto at = std::find_if(m_games.begin(), m_games.end(), [&](const FoundGame &x) { return x.at == from; });
            if (at != m_games.end())
                *at = g;
            else if (m_games.size() < kMaxGames)
                m_games.push_back(g);
        }
        m_games.erase(std::remove_if(m_games.begin(), m_games.end(), [&](const FoundGame &g) { return now - g.heard > kForgetMs; }), m_games.end());
        // a game on this computer answers under all of its addresses: the first one other computers can use stays
        const auto rank = [this](uint32_t ip) { // -1: another computer's
            for (size_t i = 0; i < m_own.size(); ++i)
                if (m_own[i].ip == ip)
                    return static_cast<int>(i);
            return ip == 0x7F000001u ? static_cast<int>(m_own.size()) : -1;
        };
        const std::vector<FoundGame> all = m_games;
        m_games.erase(std::remove_if(m_games.begin(), m_games.end(),
                                     [&](const FoundGame &g) {
                                         const int r = rank(g.at.ip);
                                         return std::any_of(all.begin(), all.end(), [&](const FoundGame &x) { return x.at.port == g.at.port && rank(x.at.ip) >= 0 && rank(x.at.ip) < r; });
                                     }),
                      m_games.end());
        std::sort(m_games.begin(), m_games.end(), [](const FoundGame &a, const FoundGame &b) { return a.at.ip != b.at.ip ? a.at.ip < b.at.ip : a.at.port < b.at.port; });
    }
}
