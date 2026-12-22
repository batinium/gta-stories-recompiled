// [ios] The interface number of San Andreas' game pack for iPhone / iPad (docs/IOS.md "The game pack"). The app refuses a pack with
// another number. Raise it, in the same commit, when a change alters what the recompiled code is compiled against: the runtime's
// headers (ps2xRuntime/include) or src/android/pack_abi.h, which the packs of both phones share. tools/pack_abi_check.py says when
// those headers changed. Where the recompiler puts the game's tables is checked by itself (the stamp's layout).
#pragma once

#define SA_IOS_PACK_ABI 1
