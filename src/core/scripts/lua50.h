// [core] Lua 5.0 on the host, for PS2 games whose scripts are Lua 5.0 bytecode but which carry no compiler (third_party/lua50):
//   - compile(): a mod's .lua source to the bytecode such a game loads (float numbers, 4-byte sizes, little endian: the header
//     1B 4C 75 61 50 01 04 04 04 06 08 09 09 04), or the first mistake with its line;
//   - strings(): the string library (string.format, find, gsub ...) the games left out, run here on plain values.
// No game's name or address: what a game does with the bytes is its own part.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace core::lua50
{
    struct Compiled
    {
        bool ok = false;
        std::vector<uint8_t> bytes; // the chunk
        std::string error;          // "main.lua:12: 'end' expected near 'x'"
        int line = 0;               // of the error, 0 if not known
    };
    // `name` is the file's name as the error and the game's own messages show it. `strip`: no line numbers and local names,
    // as luac -s (what the games' own scripts are).
    Compiled compileSource(std::string_view source, const std::string &name, bool strip = false);

    // A plain value that goes in and out of strings()
    struct Value
    {
        enum Type : uint8_t
        {
            Nil,
            Boolean,
            Number,
            String
        } type = Nil;
        float number = 0.0f;
        bool boolean = false;
        std::string text;
        static Value of(float n) { Value v; v.type = Number, v.number = n; return v; }
        static Value of(std::string s) { Value v; v.type = String, v.text = std::move(s); return v; }
    };
    // string.<function>(args...) of Lua 5.0 ("format", "sub", "find", "gsub" with a text to put in ...). False: an error (in
    // `error`, as Lua says it) or no such function. Any thread (one at a time).
    bool strings(const std::string &function, const std::vector<Value> &args, std::vector<Value> &results, std::string &error);
    // the names strings() knows
    std::vector<std::string> stringFunctions();
}
