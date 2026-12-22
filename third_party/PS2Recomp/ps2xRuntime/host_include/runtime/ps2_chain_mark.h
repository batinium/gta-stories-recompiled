// [sa] The mark qword of ps2_chain_observer.h with an imm wider than VIF MARK's 16-bit IMMEDIATE: a mark handler's table can hold
// more than 32767 entries (HD total-conversion mods). The bits above 16 travel in the IMMEDIATE of the qword's third word, a NOP.
// (Not in ps2_chain_observer.h: the text of the headers below include/ is the game packs' interface.)
#pragma once

#include <cstdint>
#include <cstring>

namespace ps2chain
{
    constexpr uint32_t kMarkImmBits = 30;

    // the qword the walker puts into the chain copy: MARK, NOP (length), NOP (imm's high bits), NOP
    inline void markQword(uint32_t imm, uint32_t units, uint32_t (&q)[4])
    {
        q[0] = 0x07000000u | (imm & 0xFFFFu);
        q[1] = units & 0x00FFFFFFu;
        q[2] = (imm >> 16) & ((1u << (kMarkImmBits - 16)) - 1u);
        q[3] = 0u;
    }

    // a mark handler's whole imm from its arguments (the MARK's IMMEDIATE; next / avail: the stream after the MARK code).
    // A third word that is not such a NOP (a MARK of the game's own): the 16 bits alone
    inline uint32_t markImm(uint32_t imm16, const uint8_t *next, uint32_t avail)
    {
        uint32_t high = 0u;
        if (next && avail >= 8u)
            std::memcpy(&high, next + 4, sizeof(high));
        if (high >> (kMarkImmBits - 16))
            high = 0u;
        return (imm16 & 0xFFFFu) | (high << 16);
    }
}
