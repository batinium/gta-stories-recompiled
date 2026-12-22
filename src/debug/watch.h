// The guest write / read watch (watch.cpp: SA_WATCH, SA_RWATCH, SA_WATCH_STACK, SA_WATCH_STRIDE, SA_WATCH_MAX).
#pragma once

#include <cstdint>

namespace gtasa
{
    // Main thread, before the game runs: reads the switches and arms what they ask for. [codeLow, codeEnd) is the game's code: with
    // SA_WATCH_STACK a word on the guest stack in that range is listed as a caller (values handed in by each game: its .text).
    void configureWatch(uint8_t *rdram, uint32_t codeLow, uint32_t codeEnd);
    // "<lo>,<hi>[,<value>[,<mask>]]" as SA_WATCH, armed now (the rig's / control channel's `watch`). False: a malformed spec.
    bool armWatch(const char *spec);
}
