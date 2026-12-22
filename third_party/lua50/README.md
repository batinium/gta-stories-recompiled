# Lua 5.0.2 (core, auxiliary and string libraries)

Source files of Lua 5.0.2 (https://www.lua.org/ftp/lua-5.0.2.tar.gz, sha256
a6c85d85f912e1c321723084389d63dee7660b81b8292452b190ea7190dd73bc; MIT licence, see COPYRIGHT). PS2 games of that time run
Lua 5.0 bytecode but carry no compiler; this copy turns a mod's `.lua` source into the bytecode such a game loads, and runs
the string library for its scripts (`src/core/scripts/lua50.h`).

Built as C++ inside `namespace lua50` by `src/core/scripts/lua50_build.cpp`, so it never meets another Lua in the same
program. Numbers are `float` (`lua50_config.h`), as on the PS2.

Kept: `src/*.c` and `src/*.h` without `ltests.c`, `include/*.h`, `src/lib/lauxlib.c`, `src/lib/lstrlib.c`.

Three changes, marked `[recomp]`: `ldump.c` writes sizes with `LUA_DUMP_SIZE_T` bytes (4 for the PS2) instead of the host's
`size_t`, in the header and in every string; `llimits.h` (a 64-bit host): `IntPoint` goes through `size_t`, `Instruction` is `unsigned int` (4 bytes in a chunk).
