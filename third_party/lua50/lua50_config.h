/* [recomp] Lua 5.0.2 as the PS2 games have it: float numbers, 4-byte sizes in compiled chunks (lua.h reads this as LUA_USER_H). */
#ifndef LUA50_CONFIG_H
#define LUA50_CONFIG_H

#define LUA_NUMBER float
#define LUA_NUMBER_SCAN "%f"
#define LUA_NUMBER_FMT "%.7g" /* enough for a float */
#define LUA_DUMP_SIZE_T 4

#endif
