#!/usr/bin/env python3
"""The translations: the launcher's (launcher/core/i18n.h, launcher/lang/*.lang) and the game's in-game menus' (src/ui/gametext.h,
src/ui/lang/*.lang). One file format (src/util/langfile.h), one tool.

  i18n.py extract    rewrite launcher/lang/en.lang: every text the code passes to tr() / trf() / trn() / TR_NOOP()
  i18n.py check      every language file against the code: texts it lacks, texts the code no longer has, {0} {1}
                     placeholders that differ from the English, a line without a tab
                     and the English itself: label and tooltip length, filler, a tooltip that repeats its label (README.md "Tone")
  i18n.py check --allow-missing   the same, but texts a language lacks are only listed (the old behaviour)
  i18n.py check --all             list every missing text (else the first 20 per language); the text's source file is shown
  i18n.py stats      per language: how many texts are translated
  i18n.py extract-game | check-game | stats-game   the same for the in-game menus (see below)
  i18n.py check-all  check and check-game (what the normal checks run)

The English text in the code is the key. A language file is "English<TAB>Translation" per line (\\n \\t \\\\ escapes)
with "@code" and "@name" lines on top. Exit 1 when `check` finds a problem: a text a language lacks (a new tr() text needs
its translation in every language file; a name or version that stays the same is written twice, "fmt 12.1.0<TAB>fmt 12.1.0"),
a placeholder that differs, a line without a tab. Unused texts are only listed.

The game's texts (src/ui/lang/<code>.lang, en.lang is the template) are looked up where the shared widgets draw them, so most are
plain string literals in registries and row builders, not tr() calls: extract-game reads tr / trf / trn / tagged / TR_NOOP and the
registry shapes (settings .spec / .toggle / .choice, .label / .help / .button assignments, choices lists, trainer rows, the entry
and tab tables, the F2 layout table). A text it cannot see stays English in every language: `i18n misses` (control channel, a
hidden run with SA_MENU_LANG=<code>) lists what the screen asked for and found no line for. check-game fails on a text a language
lacks (--allow-missing: only listed), a line without a tab, placeholders ({0}, %d) that differ from the English, a duplicate, a
language without @code / @name; texts the code no longer has are listed and only fail with --strict."""
import glob
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LAUNCHER = os.path.join(ROOT, "launcher")
LANG = os.path.join(LAUNCHER, "lang")
STR = r'((?:L?"(?:[^"\\]|\\.)*"\s*)+)'
PATTERNS = [re.compile(r"\b(?:tr|trf|TR_NOOP)\(\s*" + STR), re.compile(r"\btrn\(\s*" + STR + r",\s*" + STR)]


def decode(literals):
    """Adjacent C string literals to one text."""
    out = bytearray()
    for m in re.finditer(r'"((?:[^"\\]|\\.)*)"', literals):
        s, i = m.group(1), 0
        while i < len(s):
            c = s[i]
            if c == "\\" and i + 1 < len(s):
                n = s[i + 1]
                if n == "x":
                    j = i + 2
                    while j < len(s) and j < i + 4 and s[j] in "0123456789abcdefABCDEF":
                        j += 1
                    out.append(int(s[i + 2:j], 16))
                    i = j
                    continue
                out += {"n": b"\n", "t": b"\t", '"': b'"', "\\": b"\\", "'": b"'", "r": b"\r"}.get(n, n.encode())
                i += 2
                continue
            out += c.encode("utf-8")
            i += 1
    return out.decode("utf-8", "replace")


def sources():
    yield os.path.join(ROOT, "src", "core", "mods", "mod_status.h")  # the mod chips: the game shows the same texts
    yield os.path.join(ROOT, "src", "net", "reach.cpp")  # "Check connection": the game shows the same texts
    for ext in ("cpp", "mm", "h"):
        for p in glob.glob(os.path.join(LAUNCHER, "**", "*." + ext), recursive=True):
            if os.sep + "lang" + os.sep not in p and not p.endswith("i18n.h"):
                yield p
    games = os.path.join(ROOT, "games", "*")  # what a game adds to its launcher: its names (core/game.h), its part (model/game_part.h)
    yield from glob.glob(os.path.join(games, "launcher.h"))
    for ext in ("cpp", "h"):
        yield from glob.glob(os.path.join(games, "launcher", "**", "*." + ext), recursive=True)


def control_labels():
    """The names of the game's controls (src/core/mods/control_keys.h): the Mods page says which one uses a mod's key."""
    path = os.path.join(ROOT, "src", "core", "mods", "control_keys.h")
    rows = re.finditer(r'\{"[a-z0-9_]+", "[^"]+", ' + STR + r", ", open(path, encoding="utf-8").read())
    return {decode(m.group(1)): os.path.relpath(path, ROOT) for m in rows}


def first_argument(text, start):
    """The text of a call's first argument from just after its "(" (balanced, string literals skipped)."""
    depth, i, n = 0, start, len(text)
    while i < n:
        c = text[i]
        if c == '"':
            i += 1
            while i < n and text[i] != '"':
                i += 2 if text[i] == "\\" else 1
        elif c in "([{":
            depth += 1
        elif c in ")]}":
            if depth == 0:
                break
            depth -= 1
        elif c == "," and depth == 0:
            break
        i += 1
    return text[start:i]


def extract():
    found = control_labels()
    for p in sorted(sources()):
        text = open(p, encoding="utf-8").read()
        # tr(cond ? "a" : "b"): every literal of the first argument
        for m in re.finditer(r"\b(?:tr|trf)\(", text):
            arg = first_argument(text, m.end())
            if "?" in arg:
                for lit in re.finditer(STR, arg.split("?", 1)[1]):  # the condition's own literals are not texts
                    key = decode(lit.group(1))
                    if key.strip() and not re.fullmatch(r"[a-z_]+", key):  # not whitespace, not a code id
                        found.setdefault(key, os.path.relpath(p, ROOT))
        for pat in PATTERNS:
            for m in pat.finditer(text):
                for g in m.groups():
                    key = decode(g)
                    if key:
                        found.setdefault(key, os.path.relpath(p, ROOT))
    recipes = glob.glob(os.path.join(LAUNCHER, "data", "mod*", "*.json")) + glob.glob(os.path.join(ROOT, "games", "*", "launcher", "data", "mod*", "*.json"))
    for p in sorted(recipes):  # the pack page shows these through tr(variable); each game's catalogue (tools/games/<game>.json)
        with open(p, encoding="utf-8") as f:
            r = json.load(f)
        notes = [r.get(k) for k in ("summary", "page_note", "performance_note", "credits")] + [x.get("note") for x in r["parts"]] + r.get("known_issues", [])
        for key in notes + [x.get(k) for x in r["never_installed"] for k in ("what", "note")]:
            if key:
                found.setdefault(key, os.path.relpath(p, ROOT))
    return found


def esc(s):
    return s.replace("\\", "\\\\").replace("\n", "\\n").replace("\t", "\\t")


def unesc(s):
    out, i = "", 0
    while i < len(s):
        if s[i] == "\\" and i + 1 < len(s):
            out += {"n": "\n", "t": "\t"}.get(s[i + 1], s[i + 1])
            i += 2
        else:
            out += s[i]
            i += 1
    return out


# ---- the tone: short texts that say something (launcher/lang/README.md "Tone") ----
BASELINE = os.path.join(LANG, "text_baseline.txt")  # texts from before this check: lines may go, none may come
LABEL_MAX, TOOLTIP_MAX = 48, 80
FILLER = re.compile(r"\b(simply|just (?:click|press|choose|select)|seamless(?:ly)?|effortless(?:ly)?|allows? you to|lets you easily|easily|please note|note that|in order to"
                    r"|powerful|robust|leverage|utili[sz]e|ensures? that|this (?:setting|option|button|toggle|switch) (?:lets|allows|will|is used)|here you can|you can use this)\b", re.I)
SMALL_WORDS = set("a an the this that it its to of for in on at with and or is are be will you your mod mods all again".split())


def stems(text):
    return {re.sub(r"(ing|es|s|ed|e)$", "", w) for w in re.findall(r"[a-z0-9]+", text.lower()) if w not in SMALL_WORDS}


def tooltips():
    """{tooltip text: the labels drawn just above it} from the sources."""
    out = {}
    for p in sources():
        text = open(p, encoding="utf-8").read()
        for m in re.finditer(r"\btooltip\((?:[^;]*?)\btrf?\(\s*" + STR, text):
            above = text[max(0, text.rfind("\n", 0, max(0, m.start() - 500))):m.start()]
            out.setdefault(decode(m.group(1)), []).extend(decode(x.group(1)) for x in re.finditer(r"\btrf?\(\s*" + STR, above))
    return out


def tone_problems(found, tips):
    """{text: what is wrong with it}. A text without a full stop is a label, a button or a heading."""
    out = {}
    for t in found:
        limit = TOOLTIP_MAX if t in tips else 0 if re.search(r"[.!?:]($|\s)", t) or "\n" in t else LABEL_MAX
        filler = FILLER.search(t)
        repeated = next((l for l in tips.get(t, []) if l != t and stems(t) and stems(t) <= stems(l)), None)
        if filler:
            out[t] = "filler: %r" % filler.group(0)
        elif limit and len(t) > limit:
            out[t] = "%d characters, %d at most" % (len(t), limit)
        elif repeated:
            out[t] = "only repeats the label %r" % repeated
    return out


def check_tone(found):
    """The number of new texts that break the rules, and of baseline lines that are no longer needed or were added."""
    def lines(text):
        return [unesc(x) for x in text.split("\n") if x and not x.startswith("#")]
    problems = tone_problems(found, tooltips())
    known = lines(open(BASELINE, encoding="utf-8").read())
    new, stale = [t for t in problems if t not in known], [t for t in known if t not in problems]
    import subprocess  # only here: the lines of HEAD
    git = subprocess.run(["git", "show", "HEAD:" + os.path.relpath(BASELINE, ROOT).replace(os.sep, "/")], cwd=ROOT, capture_output=True)
    added = [t for t in known if t not in lines(git.stdout.decode("utf-8"))] if git.returncode == 0 else []
    for t in new:
        print("  tone: %r (%s): %s" % (t, found[t], problems[t]))
    for t in stale:
        print("  tone: no longer needed in text_baseline.txt, take the line out: %r" % t)
    for t in added:
        print("  tone: text_baseline.txt may only shrink, write a shorter text: %r" % t)
    return len(new) + len(stale) + len(added)


def read_lang(path):
    info, lines, bad = {}, {}, []
    for n, line in enumerate(open(path, encoding="utf-8").read().split("\n"), 1):
        line = line.rstrip("\r")
        if not line or line.startswith("#"):
            continue
        if line.startswith("@"):
            k, _, v = line[1:].partition(" ")
            info[k] = v
        elif "\t" in line:
            k, _, v = line.partition("\t")
            if v:
                lines[unesc(k)] = unesc(v)
        else:
            bad.append(n)
    return info, lines, bad


def placeholders(s):
    return sorted(re.findall(r"\{\d*\}", s))


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    cmd = args[0] if args else "check"
    allow_missing = "--allow-missing" in sys.argv[1:]
    show_all = "--all" in sys.argv[1:]
    if cmd in ("extract-game", "check-game", "stats-game"):
        import i18n_game
        return i18n_game.main(cmd, strict="--strict" in sys.argv[1:], allow_missing=allow_missing)
    if cmd == "check-all":  # what the normal checks run: the launcher's texts, then the game's
        import i18n_game
        sys.argv = [sys.argv[0], "check"] + [a for a in sys.argv[1:] if a.startswith("--") and a != "--strict"]
        return 1 if main() | i18n_game.main("check-game", strict="--strict" in sys.argv, allow_missing=allow_missing) else 0
    found = extract()
    if cmd == "extract":
        os.makedirs(LANG, exist_ok=True)
        with open(os.path.join(LANG, "en.lang"), "w", encoding="utf-8", newline="\n") as f:
            f.write("# The template: every text of the launcher (tools/i18n.py extract). Copy it to <code>.lang, set @code and\n"
                    "# @name, and write the translation after the tab. Keep {0} {1} where the English has them.\n@code en\n@name English\n")
            for k in sorted(found):
                f.write(esc(k) + "\t\n")
        print("%d texts -> launcher/lang/en.lang" % len(found))
        return 0
    problems = check_tone(found) if cmd == "check" else 0
    for path in sorted(glob.glob(os.path.join(LANG, "*.lang"))):
        info, lines, bad = read_lang(path)
        code = info.get("code", "?")
        if code == "en":
            continue
        missing = [k for k in found if k not in lines]
        unused = [k for k in lines if k not in found]
        wrong = [k for k in lines if k in found and placeholders(k) != placeholders(lines[k])]
        if cmd == "stats":
            print("%-8s %-14s %4d / %d translated" % (code, info.get("name", ""), len(found) - len(missing), len(found)))
            continue
        print("%s (%s): %d translated, %d missing, %d unused" % (code, os.path.basename(path), len(found) - len(missing), len(missing), len(unused)))
        for n in bad:
            print("  line %d has no tab" % n)
        for k in wrong:
            print("  placeholders differ: %r -> %r" % (k, lines[k]))
        shown = missing if show_all else missing[:20]
        for k in shown:
            print("  missing: %r (%s)" % (k, found[k]))
        if len(shown) < len(missing):
            print("  ... and %d more missing (--all lists them)" % (len(missing) - len(shown)))
        for k in unused[:10]:
            print("  unused: %r" % k)
        problems += len(bad) + len(wrong) + (0 if allow_missing else len(missing))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
