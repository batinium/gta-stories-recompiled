// The load order of the mods as a list of names (the last one wins), and the two changes the Mods page makes to it: one mod wins over
// another, and a mod (or a pack's mods) is put in another place. Pure, so tests/mod_order checks it without a window; the new list goes
// to disk in one write (tools/mods.py order, model/mods_native.h).
#pragma once

#include <algorithm>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace launcher::modorder
{
    using Names = std::vector<std::string>;
    using Shared = std::set<std::pair<std::string, std::string>>; // two mods with a file in common, both ways round

    // `order` changed so that `winner` loads after `loser`, and every other two mods that share files stay as they are. What has to
    // load after the winner moves with it. In a ring (the winner loses to X, X loses to the loser) one of the others must turn too: X
    // stays where it is, so the winner then wins over X as well; `also` names those.
    inline Names withWinner(const Names &order, const Shared &shared, const std::string &winner, const std::string &loser, Names *also = nullptr)
    {
        const auto w = std::find(order.begin(), order.end(), winner), l = std::find(order.begin(), order.end(), loser);
        if (w == order.end() || l == order.end() || w >= l)
            return order; // not there, or it wins already
        const Names part(w, l + 1);
        auto share = [&](const std::string &a, const std::string &b) { return shared.count({a, b}) > 0; };
        std::set<std::string> stays = {loser}, moves = {winner}; // what must load before the loser; what must load after the winner
        for (size_t i = part.size() - 1; i-- > 1;)
            if (std::any_of(stays.begin(), stays.end(), [&](const std::string &s) { return share(part[i], s); }))
                stays.insert(part[i]);
        for (size_t i = 1; i + 1 < part.size(); ++i)
        {
            if (stays.count(part[i]))
            {
                if (also && share(winner, part[i]))
                    also->push_back(part[i]);
            }
            else if (std::any_of(moves.begin(), moves.end(), [&](const std::string &m) { return share(m, part[i]); }))
                moves.insert(part[i]);
        }
        Names out(order.begin(), w);
        for (const bool moved : {false, true})
            for (const std::string &n : part)
                if ((moves.count(n) > 0) == moved)
                    out.push_back(n);
        out.insert(out.end(), l + 1, order.end());
        return out;
    }

    // `order` with `block` (kept in its own order) directly before `before`; "" or a name of the block's own: at the end
    inline Names movedBefore(const Names &order, const Names &block, const std::string &before)
    {
        Names rest, moved;
        for (const std::string &n : order)
            (std::find(block.begin(), block.end(), n) != block.end() ? moved : rest).push_back(n);
        rest.insert(std::find(rest.begin(), rest.end(), before), moved.begin(), moved.end());
        return rest;
    }
}
