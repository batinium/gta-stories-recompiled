#!/usr/bin/env python3
"""The in-game menus' texts (src/ui/gametext.h, src/ui/lang/*.lang): find them in the code, check every language file.
Run through tools/i18n.py (extract-game, check-game, stats-game); the file format and helpers are i18n.py's.

What counts as a text: a string literal in one of the shapes below. The shared widgets look the English text up where they draw it,
so most texts are plain literals handed to a registry or a row builder, not tr() calls. A text in a shape not listed here stays English
in every language; `i18n misses` (control channel) shows what the screen asked for and found no line for, and the shape is added here.

  explicit        tr("...") trs trf trn tagged TR_NOOP (trf / tagged / trn patterns carry {0} {1})
  settings        .spec(key, LABEL, HELP ...) .toggle .choice(key, LABEL, HELP, {{CHOICE, v}...}) .menuKey, Rows{PAGE, SECTION},
                  .label / .help / .button / .lockedNote / .title / .note / .saveLabel = "...", choices = {{"...", n}...}
  F2 layout       the categories, sub-categories, groups and label overrides of src/settings/settings_layout.cpp
  trainer rows    sub / toggle / action / info / number / row("...") in the trainer, the Mods tab and the world pages
  listed tables   TABLES below: the literals of one table or function of one file (feature rows, pad button names, category words)
  tables          the unified menu's entries {id, tab, TITLE, HELP, ...}, tabs add(id, TITLE, GROUP, HELP, ...), {TITLE, HELP}
                  pairs of the help table
"""
import glob
import os
import re

import i18n

ROOT = i18n.ROOT
LANG = os.path.join(ROOT, "src", "ui", "lang")
STR = i18n.STR
LIT = re.compile(r'L?"((?:[^"\\]|\\.)*)"')

# where texts live (everything under src/ that builds a menu, a toast, a registry)
SCAN_DIRS = ["src/ui", "src/core", "src/game", "src/settings", "src/platform/touch", "src/util/settings_rows.h"]
SCAN_FILES = ["src/main.cpp", "src/net/reach.cpp", "src/android/feel.cpp"]
SKIP = ("sa_fntrace", "sa_cleo_opcodes", "sa_lua_prelude")

# file -> [(what starts the table or the function: the next { } block is read, {options})]: every literal in it that looks like a text.
# prefix / suffix: what the code puts around it ("Remap " + "Cross"); only: a pattern the literal must match; plus: texts the code builds.
TABLES = {
    "sa_lua.cpp": [(r"int l_tr\(", {"plus": ("Up", "Down", "choose", "back", "Up/Down  Enter  Back")})],  # ui.menu of the scripts (sa_lua_prelude.inc)
    "sa_vehfeat.cpp": [(r"const Row rows\[\] =", {}), (r"const KeyRow keys\[\] =", {})],
    "sa_envpage.cpp": [(r"std::vector<Row> r =", {"not": r".*\.$"}), (r"std::vector<Row> r =", {"only": r".*\.$", "suffix": " Applies after a restart."})],
    "sa_limits.cpp": [(r"constexpr CapInfo kCaps\[kNumCaps\] =", {"not": r"[a-z_]+$"})],
    "sa_controls.cpp": [(r"constexpr PadMapEntry kPadMap\[16\] =", {}), (r"const targets\[16\] =", {"prefix": "Remap "}), (r"const targets\[16\] =", {"plus": tuple("Remap " + b for b in ("L1", "L2", "L3", "R1", "R2", "R3"))}), (r"sources\.push_back\((?=\{\")", {})],
    "sa_padchord.cpp": [(r"const kButtonNames\[\] =", {})],
    "tool_keys_core.h": [(r"const ToolInfo table\[kToolCount\] =", {"not": r"[a-z]+$"})],
    "tool_keys.cpp": [(r"s\.choices =", {"not": r"[A-Z][a-z]+\+[A-Z][a-z]+$"})],
    "sa_dbgoverlay.cpp": [(r"s\.choices =", {})],
    "sa_foliage.cpp": [(r"lookRow\(\"graphics\.foliage_distance\"", {"plus": ("100% (as detail distance)",)})],
    "upscale_settings.cpp": [(r"const char \*kUpscalerHelp =", {"plus": ("How a smaller picture is enlarged to the window.",)})],
    "sa_profile.cpp": [(r"addButton\(kBattery,", {"plus": ("Battery", "30 fps and PS2 detail. Cool and long on battery.", "30 fps at twice the resolution, light texture filtering, a little more traffic.",
                                                           "60 fps and more detail, for fast phones and tablets.")})],
    "pad_choice.cpp": [(r"\"Controller \" \+", {"plus": tuple("Controller %d" % i for i in range(1, 5))})],
    "menu_touch_draw.cpp": [(r"void drawGo\(", {"plus": ("Go",)})],
    "touch_slots.cpp": [(r"\"Custom \" \+", {"plus": tuple("Custom %d" % i for i in range(1, 9))})],
    "sa_coop.cpp": [(r"const char \*modeName\(int m\)", {}), (r'"Two players: pad = player 2"', {"plus": ("Two players: pad = player 2", "Shared: keyboard + pad = player 1")})],
    "net.cpp": [(r"const char \*failureMessage\(Failure f\)", {})],
    "sa_modmgr_verdict.cpp": [(r"const char \*groupTitle\(WhyGroup g\)", {}), (r"appliedText\(const std::string &kind\)", {"only": r".* .*"})],
    "sa_modmgr_detail.cpp": [(r"kindWords\(Kind k\)", {})],
    "sa_modmgr_catalog.cpp": [(r"const char \*categoryName\(Category c\)", {})],
    "sa_trainer_lists.cpp": [(r"std::vector<Cat> c =", {}), (r"kModVehicles =(?=[^;]*;)", {"plus": ("Mod vehicles", "a mod's new vehicle")}), (r"const char \*weaponCategory\(int id\)", {}),
                             (r"&pedCategories\(\)", {}), (r"&weather\(\)", {}), (r"&cheats\(\)", {})],
    "sa_trainer_places.cpp": [(r'"Countryside / desert"', {"plus": ("Countryside / desert", "Airports", "Safehouses", "Interiors", "Two-player markers")})],
    "mod_meta.h": [(r"static const char \*const l\[\] =(?= \{\"Vehicles\")", {})],
    "sa_trainer_vehicle.cpp": [(r"kCatName\[\w*\] =", {})],
    "sa_tuning.cpp": [(r"const char \*slotName\(int slot\)", {})],
    "sa_menu_tabs.cpp": [(r"kTitles\[kModsPageCount\] =", {})],
}

EXPLICIT = re.compile(r"\b(?:tr|trs|trf|tagged|TR_NOOP)\(")
EXPLICIT_N = re.compile(r"\btrn\(")
# call name -> which arguments (0-based) are texts
CALLS = {
    "spec": (1, 2), "toggle": (1, 2), "choice": (1, 2), "menuKey": (1, 2), "lookRow": (1, 2), "addAction": (1, 2, 3),  # settings::Rows (key, label, help, ...)
}
ROW_CALLS = ("sub", "toggle", "action", "info", "number", "row", "pickRow", "listRow", "page", "plainRow", "modSubRow", "actionRow", "toggleRow", "infoRow", "subRow", "choiceRow", "toolRow", "settingChoiceRow")  # first argument: the row's label
ASSIGN = re.compile(r"\.(label|help|button|lockedNote|title|note|saveLabel|hint|sub|chip|headline|badgeText)\s*=\s*" + STR + r"\s*[;,)]")
ASSIGN_COND = re.compile(r"\.(label|help|button|title|note|sub|value|saveLabel)\s*=\s*[^;\"]*\?\s*" + STR + r"\s*:\s*" + STR)
CHOICE_ITEM = re.compile(r"\{\s*" + STR + r"\s*,\s*[-\w:+ ()*/.%]+\}")
PAIR = re.compile(r"^\s*\{\s*" + STR + r"\s*,\s*" + STR + r"\s*\}\s*,?\s*(//.*)?$", re.M)


def decode(lits):
    return i18n.decode(lits)


def text_ok(key, shape=True):
    """A key worth translating: has a letter, is not a code id (a_b, a.b), not a format-only or path-like text."""
    k = key.strip()
    if not k or not re.search(r"[A-Za-z]{2}", k):
        return False
    if shape and (key[0] in " \n\t,:;)." or key[-1] in " \n\t"):  # a piece of a longer text that code joins: no screen asks for it alone
        return False
    if re.fullmatch(r"[a-z0-9_.:/\-]+", k) and re.search(r"[_.:/\d-]", k):  # an id, a key name, a file name (a plain word is a text)
        return False
    if k.startswith(("SA_", "%", "/", ".")) or "://" in k:
        return False
    if not re.search(r"[A-Za-z]", re.sub(r"\b(?:MB|GB|KB|fps|ms|min|s|x|px|Hz|kHz|PS2|HD|FPS|V|K)\b", "", re.sub(r"[\d\s.,:%+\-/()]", "", k))):
        return False  # numbers with units ("120 fps", "+12 MB", "4:3"): the same in every language
    if re.fullmatch(r"[A-Z0-9_]+", k) and "_" in k:  # CONSTANT_NAME
        return False
    return True


def split_args(text, start):
    """The arguments of a call from just after its "(" (balanced; string literals and char literals skipped): [(start, end)]."""
    out, depth, i, n, a = [], 0, start, len(text), start
    while i < n:
        c = text[i]
        if c == '"':
            i += 1
            while i < n and text[i] != '"':
                i += 2 if text[i] == "\\" else 1
        elif c == "'":
            i += 1
            while i < n and text[i] != "'":
                i += 2 if text[i] == "\\" else 1
        elif c in "([{":
            depth += 1
        elif c in ")]}":
            if depth == 0:
                out.append((a, i))
                return out
            depth -= 1
        elif c == "," and depth == 0:
            out.append((a, i))
            a = i + 1
        i += 1
    return out


def literal_texts(arg):
    """The text when the argument is only string literals (adjacent ones joined; std::string( ) / a ternary allowed), else None."""
    a = arg.strip()
    m = re.fullmatch(r"(?:std::string\()?\s*((?:L?\"(?:[^\"\\]|\\.)*\"\s*)+)\)?", a)
    if m:
        return [decode(m.group(1))]
    if "?" in a and ":" in a and re.search(r'\?\s*(?:std::string\()?"', a):  # cond ? "a" : "b" (a branch that is not a literal is left out)
        lits = [decode(x.group(1)) for x in re.finditer(STR, a.split("?", 1)[1])]
        if lits:
            return lits
    return None


def sourceFiles():
    out = []
    for d in SCAN_DIRS:
        p = os.path.join(ROOT, d)
        if os.path.isfile(p):
            out.append(p)
            continue
        for ext in ("cpp", "h", "inc", "mm"):
            out += glob.glob(os.path.join(p, "**", "*." + ext), recursive=True)
    out += [os.path.join(ROOT, f) for f in SCAN_FILES]
    return sorted(f for f in set(out) if os.path.isfile(f) and not any(k in os.path.basename(f) for k in SKIP) and os.path.basename(f) not in ("gametext.cpp", "gametext.h") and os.sep + "lang" + os.sep not in f)


def blank_comments(text):
    """Comments blanked (same length), so a quoted example in a comment is no text."""
    out, i, n = [], 0, len(text)
    while i < n:
        c = text[i]
        if c == '"':
            j = i + 1
            while j < n and text[j] != '"':
                j += 2 if text[j] == "\\" else 1
            out.append(text[i:j + 1])
            i = j + 1
        elif c == "/" and i + 1 < n and text[i + 1] == "/":
            j = text.find("\n", i)
            j = n if j < 0 else j
            out.append(" " * (j - i))
            i = j
        elif c == "/" and i + 1 < n and text[i + 1] == "*":
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append(re.sub(r"[^\n]", " ", text[i:j]))
            i = j
        else:
            out.append(c)
            i += 1
    return "".join(out)


def block_after(text, start):
    """The { } block that starts at or after `start` (balanced; string and character literals skipped)."""
    i = n = text.find("{", start)
    depth = 0
    while 0 <= i < len(text):
        c = text[i]
        if c in "\"'":
            q = c
            i += 1
            while i < len(text) and text[i] != q:
                i += 2 if text[i] == "\\" else 1
        elif c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return text[n:i + 1]
        i += 1
    return ""


def table_texts(base, text):
    """The texts of the file's listed tables (TABLES); a table that is no longer there is an error: the list must follow the code."""
    out = []
    for start, opt in TABLES.get(base, ()):
        hits = list(re.finditer(start, text))
        if not hits:
            raise SystemExit("i18n_game.TABLES: %s has no %r any more" % (base, start))
        out += opt.get("plus", ())
        for m in hits if "plus" not in opt else ():
            for lit in re.finditer(STR, block_after(text, m.end())):
                k = decode(lit.group(1))
                if text_ok(k) and re.match(opt.get("only", ""), k) and not ("not" in opt and re.match(opt["not"], k)):
                    out.append(opt.get("prefix", "") + k + opt.get("suffix", ""))
    return out


def collect():
    """{English text: first source file} for the whole game."""
    found = {}

    def add(key, path, shape=True):
        if text_ok(key, shape):
            found.setdefault(key, os.path.relpath(path, ROOT))

    for path in sourceFiles():
        raw = open(path, encoding="utf-8", errors="replace").read()
        text = blank_comments(raw)
        base = os.path.basename(path)
        for k in table_texts(base, text):
            add(k, path)
        # explicit
        for m in EXPLICIT.finditer(text):
            args = split_args(text, m.end())
            if args:
                for k in literal_texts(text[args[0][0]:args[0][1]]) or []:
                    add(k, path, shape=False)  # a tr() call asks for exactly this text, pieces and all
        for m in EXPLICIT_N.finditer(text):
            for a in split_args(text, m.end())[:2]:
                for k in literal_texts(text[a[0]:a[1]]) or []:
                    add(k, path)
        # settings registrations: Rows::spec / toggle / choice / menuKey / lookRow (member calls) with a literal label
        for m in re.finditer(r"(?:[.>]|\b(?=addAction\(\"))(spec|toggle|choice|menuKey|lookRow|addAction)\(", text):
            args = split_args(text, m.end())
            for i in CALLS[m.group(1)]:
                if i < len(args):
                    for k in literal_texts(text[args[i][0]:args[i][1]]) or []:
                        add(k, path)
            if m.group(1) in ("choice", "lookRow") and len(args) > 3:
                for c in CHOICE_ITEM.finditer(text[args[3][0]:args[3][1]]):
                    add(decode(c.group(1)), path)
        for m in re.finditer(r"\bRows\s*\w*\s*[{(]\s*" + STR + r"\s*,\s*" + STR, text):
            add(decode(m.group(1)), path), add(decode(m.group(2)), path)
        for m in re.finditer(r"\bsettings::Rows\s+\w+\s*\{\s*" + STR + r"\s*,\s*" + STR, text):
            add(decode(m.group(1)), path), add(decode(m.group(2)), path)
        for m in ASSIGN.finditer(text):
            add(decode(m.group(2)), path)
        for m in ASSIGN_COND.finditer(text):
            add(decode(m.group(2)), path), add(decode(m.group(3)), path)
        # a page's title by its number, the marks at the end of a row, why the garage says no
        for m in re.finditer(r"const char \*\w*[tT]itle\((?:int|const) ?[^)]*\)\s*\{", text):
            for lit in re.finditer(STR, block_after(text, m.end() - 1)):
                add(decode(lit.group(1)), path)
        for m in re.finditer(r"(?:\bmarks\.push_back\(\{|\brefuse\(why, )" + STR, text):
            add(decode(m.group(1)), path)
        # choices lists
        for m in re.finditer(r"\b(?:choices|corners|steps)\b\s*(?:=|\.push_back\(|\{)", text):
            end = text.find(";", m.end())
            for c in CHOICE_ITEM.finditer(text[m.end():end if end > 0 else m.end() + 4000]):
                add(decode(c.group(1)), path)
        for m in re.finditer(r"std::vector<settings::Choice>\s+\w+\s*=\s*", text):
            end = text.find(";", m.end())
            for c in CHOICE_ITEM.finditer(text[m.end():end if end > 0 else m.end() + 4000]):
                add(decode(c.group(1)), path)
        for m in re.finditer(r"s\.choices\.push_back\(\{\s*" + STR, text):
            add(decode(m.group(1)), path)
        # trainer rows (first argument, and a help argument where the builder takes one)
        if base.startswith(("sa_trainer", "sa_menu_tabs", "sa_modplaces", "sa_modmgr", "sa_modkeys", "sa_keymap_view", "sa_coop", "sa_trainer_world", "sa_wardrobe")):
            for m in re.finditer(r"(?<![\w.:>])(?:%s)\(\s*" % "|".join(ROW_CALLS), text):
                args = split_args(text, text.index("(", m.start()) + 1)
                for a in args:
                    if not text[a[0]:a[1]].lstrip().startswith("["):  # a lambda
                        for k in literal_texts(text[a[0]:a[1]]) or []:
                            add(k, path)
        # button prompts: act(Act::X, LABEL, TOUCH[, key]), text(LABEL, TOUCH, PAD), finger(TEXT), shortcut(KEY, LABEL)
        if base in ("prompts_menus.cpp", "prompts_core.cpp", "prompts.cpp"):
            for name, idx in (("act", (1, 2)), ("text", (0, 1, 2)), ("finger", (0,)), ("shortcut", (1,)), ("pill", (1,))):
                for m in re.finditer(r"(?<![\w.:>])%s\(" % name, text):
                    args = split_args(text, m.end())
                    for i in idx:
                        if i < len(args):
                            for k in literal_texts(text[args[i][0]:args[i][1]]) or []:
                                add(k, path)
        # the key bindings table: {"id", SECTION, LABEL, HELP, default key}
        if base == "control_keys.h":
            for m in re.finditer(r"\{\"[a-z0-9_]+\"\s*,\s*" + STR + r"\s*,\s*" + STR + r"\s*,\s*" + STR + r"\s*,\s*(?:platform::|Key::)", text):
                for g in (1, 2, 3):
                    add(decode(m.group(g)), path)
        # entry table {id, tab, TITLE, HELP, W, fn}
        if base == "sa_menu_entries.cpp":
            for m in re.finditer(r"\{\s*\"[a-z0-9_.]+\"\s*,\s*\"[a-z0-9_]+\"\s*,\s*" + STR + r"\s*,\s*" + STR, text):
                add(decode(m.group(1)), path), add(decode(m.group(2)), path)
        # tabs: add("id", TITLE, GROUP, HELP, ...)
        for m in re.finditer(r"(?<![\w.])add\(\s*\"[a-z0-9_]+\"\s*,\s*" + STR + r"\s*,\s*" + STR + r"\s*,\s*" + STR, text):
            for g in (1, 2, 3):
                add(decode(m.group(g)), path)
        # {TITLE, HELP} pairs of the help table
        if base in ("sa_trainer_help_table.inc",):
            for m in PAIR.finditer(text):
                add(decode(m.group(1)), path), add(decode(m.group(2)), path)
        # F2 layout
        if base == "settings_layout.cpp":
            for m in re.finditer(r"\b(R|RL|A|AL)\(\s*\"[^\"]*\"\s*,\s*" + STR + r"(?:\s*,\s*" + STR + r")?(?:\s*,\s*" + STR + r")?", text):
                for g in m.groups()[1:]:
                    if g:
                        add(decode(g), path)
            for m in re.finditer(r"\bcategories\(\)[^{]*\{\s*(?:static\s+const[^{]*)?\{([^}]*)\}", text):
                for k in LIT.finditer(m.group(1)):
                    add(decode('"' + k.group(1) + '"'), path)
    return found


def esc(s):
    return i18n.esc(s)


def read(path):
    return i18n.read_lang(path)


def spec_of(s):
    """The printf conversions of a text (%d, %s, %%): they must match, a different one would crash snprintf."""
    return sorted(re.findall(r"%[-+#0]*\d*(?:\.\d+)?[diouxXeEfgGcsp]", s.replace("%%", "")))


def lang_files():
    return sorted(p for p in glob.glob(os.path.join(LANG, "*.lang")))


def write_template(found):
    os.makedirs(LANG, exist_ok=True)
    with open(os.path.join(LANG, "en.lang"), "w", encoding="utf-8", newline="\n") as f:
        f.write("# The template: every text of the in-game menus (tools/i18n.py extract-game). Copy it to <code>.lang, set @code and\n"
                "# @name, and write the translation after the tab. Keep {0} {1} and %d where the English has them.\n"
                "# Leave a text out and the game shows the English.\n@code en\n@name English\n")
        for k in sorted(found):
            f.write(esc(k) + "\t\n")
    return len(found)


def check(strict=False, quiet=False, allow_missing=False):
    """Returns the number of problems; prints a summary per language."""
    found = collect()
    problems = 0
    for path in lang_files():
        info, lines, bad = read(path)
        code = info.get("code", "?")
        if code == "en":
            continue
        base = os.path.basename(path)
        missing = [k for k in found if k not in lines]
        unused = [k for k in lines if k not in found]
        wrong = [k for k in lines if i18n.placeholders(k) != i18n.placeholders(lines[k]) or spec_of(k) != spec_of(lines[k])]
        errs = []
        if not info.get("code") or not info.get("name"):
            errs.append("  needs @code and @name")
        for n in bad:
            errs.append("  line %d has no tab" % n)
        for k in wrong:
            errs.append("  placeholders differ: %r -> %r" % (k, lines[k]))
        if not quiet:
            print("%s (%s): %d translated, %d missing (shown in English), %d unused" % (code, base, len(found) - len(missing), len(missing), len(unused)))
            for e in errs:
                print(e)
            for k in missing[:8]:
                print("  missing: %r (%s)" % (k, found[k]))
            if len(missing) > 8:
                print("  ... and %d more missing" % (len(missing) - 8))
            for k in unused[:5]:
                print("  unused: %r" % k)
        problems += len(errs) + (0 if allow_missing else len(missing)) + (len(unused) if strict else 0)
    return problems


def stats():
    found = collect()
    print("%-8s %-14s %5d texts in the code" % ("en", "English", len(found)))
    for path in lang_files():
        info, lines, _ = read(path)
        if info.get("code") == "en":
            continue
        have = sum(1 for k in found if k in lines)
        print("%-8s %-14s %5d / %d translated, %d still English" % (info.get("code", "?"), info.get("name", ""), have, len(found), len(found) - have))


def main(cmd, strict=False, allow_missing=False):
    if cmd == "extract-game":
        n = write_template(collect())
        print("%d texts -> src/ui/lang/en.lang" % n)
        return 0
    if cmd == "stats-game":
        stats()
        return 0
    return 1 if check(strict, allow_missing=allow_missing) else 0
