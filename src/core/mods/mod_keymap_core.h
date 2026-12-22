// [sa] Mod key remapping, the stored part (docs/MODS.md "Changing a mod's keys", docs/CLEO.md): what the player chose for the keys a mod's scripts ask
// for. Plain std C++ (no game, no UI, no platform): the game (sa_modkeymap.*), the launcher's Mods page and the headless check
// (tests/modkeymap, tools/modkeymap_check.py) read and write the file through THESE functions, so there is one set of rules.
//
// A rule says: "when script S of mod M asks for key X, answer with the player's key (or pad buttons) Y". The mod's files are never touched; the
// game's own script hosts do the translating (sa_cleo.cpp 0AB0 / pad 3 / 0ADC, sa_lua.cpp keys.*).
//   kind k  a key the script tests (CLEO 0AB0, pad 3 digit zones, Lua keys.down / keys.on / events "key"): ask = the key's name ("F7", "K", "1")
//   kind w  a typed word (CLEO 0ADC TEST_CHEAT): ask = the word in capitals; the target key fires the word once per press, for that script only
//   kind l  a key a Lua mod asks for: ask = the key's name; file is "" (one Lua VM per mod)
// target: a key's name as platform::keyName spells it, or "pad:l1+r1+cross" (pad buttons held together, names in padButtonNames()).
//
// File: modkeys.ini next to sa.ini (the settings home; a member of the settings profiles, so a profile carries it; a mod update or an off / on
// switch of the mod never touches it). One line per rule, plus two housekeeping lines:
//   modkey.<mod>|<file>|<k|w|l>|<ask>.t = <target>        (the parts percent-encoded where they hold  % | = ; # . newline)
//   notified.<mod> = 1                                      the "This mod uses F7" notice was shown for this mod
//   seeded = 1                                              the mods that were installed before this feature are in `notified`
// Every other line (comments, other keys) is kept as it is. A damaged line is skipped (counted in Doc::damaged), never fatal.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace core::modkeymap
{
    enum class Kind { Key, Word, Lua };
    const char *kindToken(Kind k); // "k" "w" "l"

    struct Rule
    {
        std::string mod, file; // the mod's folder name; the script file inside it ('/' separators, "" for Lua)
        Kind kind = Kind::Key;
        std::string ask;    // see above
        std::string target; // see above
        bool operator==(const Rule &o) const { return mod == o.mod && file == o.file && kind == o.kind && ask == o.ask; }
    };

    struct Doc
    {
        std::vector<Rule> rules;
        std::vector<std::string> notified;
        bool seeded = false;
        int damaged = 0; // lines that looked like ours and could not be read
    };
    Doc readKeyDoc(const std::string &text);

    // `text` with the rule set / removed (every other line kept). A target that is not a usable name (empty, a control character, > 60 bytes) is refused.
    std::string withRule(const std::string &text, const Rule &r, bool *ok = nullptr);
    std::string withoutRule(const std::string &text, const Rule &r);
    std::string withoutMod(const std::string &text, const std::string &mod); // every rule of the mod ("Reset all")
    std::string withNotified(const std::string &text, const std::string &mod);
    std::string withSeeded(const std::string &text);

    // The rule for this ask (nullptr when none).
    const Rule *findRule(const Doc &d, const std::string &mod, const std::string &file, Kind kind, const std::string &ask);
    bool wasNotified(const Doc &d, const std::string &mod);
    // How many rules a mod has (the "3 changed" count).
    int countFor(const Doc &d, const std::string &mod);

    // ---- targets ----
    bool isPadTarget(const std::string &target);                  // "pad:..."
    const std::vector<std::string> &padButtonNames();             // "up" "down" "left" "right" "cross" "circle" "square" "triangle" "l1" "r1" "start" "select" "l3" "r3"
    std::string padTarget(const std::vector<std::string> &buttons); // canonical text ("pad:l1+r1+cross"), "" when none is a known button
    std::vector<std::string> padButtons(const std::string &target); // the known buttons of a pad target, in canonical order
    std::string targetLabel(const std::string &target);           // "F7" / "L1 + R1 + Cross"

    // ---- waiting for the player's key ----
    // The rules of "press the key you want", one step per frame, for the game's Keys page and the launcher's: nothing counts until everything
    // held at the start was let go; Esc cancels; a key is taken as it goes down; pad buttons are collected while held and taken when all are
    // let go. A key the caller refuses (reserved) changes nothing: keep calling.
    struct KeyCapture
    {
        enum class Step { Waiting, Cancelled, Key, Pad };
        bool armed = false;
        uint32_t pad = 0;   // bit i = padButtonNames()[i]
        int key = 0;        // Step::Key
        std::string target; // Step::Pad ("pad:l1+cross")
        Step frame(const std::vector<int> &pressedKeys, int escapeKey, uint32_t padHeld, bool anyKeyHeld);
    };

    // ---- what the mod itself says about a key ----
    // The first line of `text` (a readme, an ini) that names the key as a whole word, trimmed to ~100 characters; "" when none. A key named by one
    // character ("K", "2") counts only after "press" / "key" / "hit" / "hold" or inside quotes / brackets, so a stray letter is not a mention.
    std::string mentionIn(const std::string &text, const std::string &keyName);

    // Percent encoding used for the parts of a rule key (exposed for the check).
    std::string encodePart(const std::string &s);
    bool decodePart(const std::string &s, std::string &out);
}
