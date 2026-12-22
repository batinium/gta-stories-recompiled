// [ios] Compiled into a game pack's library only (docs/IOS.md "The game pack"): the stamp the app reads after loading it.
#include "ios/game_pack.h"

extern "C" __attribute__((visibility("default"), used))
const char recomp_game_stamp[] = RECOMP_PACK_STAMP_PREFIX RECOMP_PACK_STR(RECOMP_PACK_FORMAT) " abi=" RECOMP_PACK_STR(RECOMP_PACK_ABI)
                                 " headers=" RECOMP_PACK_HEADERS " game=" RECOMP_PACK_GAME
#ifdef RECOMP_PACK_LAYOUT
                                 " layout=" RECOMP_PACK_LAYOUT
#endif
    ;
