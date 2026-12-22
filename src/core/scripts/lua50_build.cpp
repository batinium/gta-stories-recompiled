// [core] Lua 5.0.2 (third_party/lua50) built as C++ inside namespace lua50, so it never meets another Lua of the same program
// (San Andreas has 5.4), and core::lua50 (lua50.h) on top of it.
#include "core/scripts/lua50.h"

#include <assert.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <cstdlib>
#include <mutex>

#define LUA_USER_H "lua50_config.h"

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wall"
#pragma clang diagnostic ignored "-Wextra"
#pragma clang diagnostic ignored "-Wdeprecated"
#pragma clang diagnostic ignored "-Wimplicit-fallthrough"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#elif defined(_MSC_VER)
#pragma warning(push, 0)
#endif

namespace lua50
{
#include "lapi.c"
#include "lcode.c"
#include "ldebug.c"
#include "ldo.c"
#include "ldump.c"
#include "lfunc.c"
#include "lgc.c"
#include "llex.c"
#include "lmem.c"
#include "lobject.c"
#include "lopcodes.c"
#include "lparser.c"
#include "lstate.c"
#include "lstring.c"
#include "ltable.c"
#include "ltm.c"
#include "lundump.c"
#include "lvm.c"
#include "lzio.c"
#include "lauxlib.c"
#include "lstrlib.c"

    // luac -s: no line numbers, local or upvalue names
    static void recompStrip(lua_State *L, Proto *f)
    {
        luaM_freearray(L, f->lineinfo, f->sizelineinfo, int);
        luaM_freearray(L, f->locvars, f->sizelocvars, struct LocVar);
        luaM_freearray(L, f->upvalues, f->sizeupvalues, TString *);
        f->lineinfo = NULL, f->sizelineinfo = 0;
        f->locvars = NULL, f->sizelocvars = 0;
        f->upvalues = NULL, f->sizeupvalues = 0;
        f->source = luaS_newliteral(L, "=(none)");
        for (int i = 0; i < f->sizep; i++)
            recompStrip(L, f->p[i]);
    }

    static int recompWrite(lua_State *, const void *p, size_t size, void *u)
    {
        auto *out = static_cast<std::vector<uint8_t> *>(u);
        out->insert(out->end(), static_cast<const uint8_t *>(p), static_cast<const uint8_t *>(p) + size);
        return 1;
    }
}

#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace core::lua50
{
    namespace L5 = ::lua50;
    using namespace ::lua50; // the library's macros (lua_isfunction, clvalue ...) name its functions without the namespace

    Compiled compileSource(std::string_view source, const std::string &name, bool strip)
    {
        Compiled out;
        L5::lua_State *L = L5::lua_open();
        if (!L)
            return out.error = "out of memory", out;
        if (source.size() >= 3 && static_cast<uint8_t>(source[0]) == 0xEF && static_cast<uint8_t>(source[1]) == 0xBB && static_cast<uint8_t>(source[2]) == 0xBF)
            source.remove_prefix(3); // a byte order mark from a Windows editor
        if (!source.empty() && source[0] == 0x1B)
        {
            L5::lua_close(L);
            return out.error = name + ": already compiled", out;
        }
        const std::string chunk = "@" + name;
        if (L5::luaL_loadbuffer(L, source.data(), source.size(), chunk.c_str()) != 0)
        {
            const char *e = L5::lua_tostring(L, -1);
            out.error = e ? e : "error";
            // "name:12: message"
            if (const size_t a = out.error.find(':'); a != std::string::npos)
                out.line = std::atoi(out.error.c_str() + a + 1);
            L5::lua_close(L);
            return out;
        }
        L5::Proto *f = clvalue(L->top - 1)->l.p;
        if (strip)
            L5::recompStrip(L, f);
        L5::luaU_dump(L, f, &L5::recompWrite, &out.bytes);
        L5::lua_close(L);
        out.ok = true;
        return out;
    }

    namespace
    {
        std::mutex g_stringsMutex;
        L5::lua_State *g_strings = nullptr; // the string library's own state, made once

        L5::lua_State *stringsState()
        {
            if (!g_strings)
            {
                g_strings = L5::lua_open();
                L5::luaopen_string(g_strings);
                L5::lua_settop(g_strings, 0);
            }
            return g_strings;
        }
    }

    std::vector<std::string> stringFunctions()
    {
        std::vector<std::string> out;
        for (const L5::luaL_reg *r = L5::strlib; r->name; ++r)
            out.push_back(r->name);
        return out;
    }

    bool strings(const std::string &function, const std::vector<Value> &args, std::vector<Value> &results, std::string &error)
    {
        std::lock_guard<std::mutex> lock(g_stringsMutex);
        L5::lua_State *L = stringsState();
        L5::lua_settop(L, 0);
        L5::lua_pushstring(L, "string");
        L5::lua_rawget(L, LUA_GLOBALSINDEX);
        L5::lua_pushstring(L, function.c_str());
        L5::lua_rawget(L, -2);
        if (!lua_isfunction(L, -1))
        {
            L5::lua_settop(L, 0);
            return error = "string." + function + " is not known", false;
        }
        L5::lua_remove(L, 1);
        for (const Value &v : args)
            switch (v.type)
            {
            case Value::Nil: L5::lua_pushnil(L); break;
            case Value::Boolean: L5::lua_pushboolean(L, v.boolean); break;
            case Value::Number: L5::lua_pushnumber(L, v.number); break;
            case Value::String: L5::lua_pushlstring(L, v.text.data(), v.text.size()); break;
            }
        if (L5::lua_pcall(L, static_cast<int>(args.size()), LUA_MULTRET, 0) != 0)
        {
            const char *e = L5::lua_tostring(L, -1);
            error = e ? e : "error";
            L5::lua_settop(L, 0);
            return false;
        }
        results.clear();
        for (int i = 1, n = L5::lua_gettop(L); i <= n; ++i)
        {
            Value v;
            switch (L5::lua_type(L, i))
            {
            case LUA_TBOOLEAN: v.type = Value::Boolean, v.boolean = L5::lua_toboolean(L, i) != 0; break;
            case LUA_TNUMBER: v.type = Value::Number, v.number = L5::lua_tonumber(L, i); break;
            case LUA_TSTRING: v.type = Value::String, v.text.assign(L5::lua_tostring(L, i), L5::lua_strlen(L, i)); break;
            default: break; // nil; a function or table never comes out of the string library
            }
            results.push_back(std::move(v));
        }
        L5::lua_settop(L, 0);
        return true;
    }
}
