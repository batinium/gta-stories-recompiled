// [ios] Compiled into each game library only (libvcs_game_<game>.dylib, tools/ios.py build; docs/IOS.md "One app, two
// games"): the interface stamp of src/android/game_abi.h as an exported symbol, which the app reads after the library is
// loaded (src/ios/ios_game_library.cpp). Android's stamp is an ELF section read from the file before loading; a Mach-O
// library is always built together with the app it goes into, so a symbol is enough here.
#include "android/game_abi.h"

#define VCS_STR2(x) #x
#define VCS_STR(x) VCS_STR2(x)

#ifndef VCS_GAME_HEADERS_HASH
#error "VCS_GAME_HEADERS_HASH comes from CMake (src/android/game_abi.cmake)"
#endif
#ifndef VCS_GAME_ID
#error "VCS_GAME_ID (the game: vcs, lcs) comes from CMake (VCS_GAME)"
#endif

extern "C" __attribute__((visibility("default"), used))
const char vcs_game_library_stamp[] = VCS_GAME_STAMP_PREFIX VCS_STR(VCS_GAME_ABI) " headers=" VCS_GAME_HEADERS_HASH
                                     " " VCS_GAME_STAMP_GAME VCS_GAME_ID;
