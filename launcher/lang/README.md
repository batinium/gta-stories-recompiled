# Launcher languages

The launcher's texts are written in English in the code and looked up with `tr("...")`. A language is one file here,
`<code>.lang` (`es.lang`, `pt-BR.lang`), built into the launcher. To add or fix one:

1. `python3 tools/i18n.py extract` refreshes `en.lang`, the template with every text.
2. Copy it to `<code>.lang`, set `@code` and `@name` (the language's own name), write the translation after the tab.
3. `python3 tools/i18n.py check [--all]` lists texts that are missing, no longer used, or whose `{0}` `{1}` placeholders differ.
   It fails (exit 1) when a language lacks a text, so a new `tr()` text needs its line in every language file (a name or
   version that stays the same is written twice); `--allow-missing` only lists them, for a new language in progress.
   `test_i18n.py` (part of `python3 -m unittest discover -s tests/tools`) runs the same check.
4. Try it without rebuilding: put the file in `<data folder>/lang/` (it replaces the built-in one), start the launcher with
   `SA_LANG=<code>` or pick it on the Language tab. A missing text shows in English.

A language nobody native has proofread yet gets `@beta 1` under `@name`: the Language page marks it "Beta" and says where to send a
correction (the issue page). Remove the line once a native speaker has read the file. A new `tr()` text is missing in every
language until it is added: `python3 tools/i18n.py check` lists the missing texts per language (`--allow-missing` for a list without failing).
Android reports Indonesian as `in`; `i18n::select` maps it to `id`. Plurals: `trn` only knows "one" (n == 1) and "other", so for
Russian, Polish and similar languages write the "other" form so that any number reads correctly ("Файлов: {0}").

Placeholders (`{0}`, `{1}`) stand for values the launcher puts in (a name, a number): keep them, they can move.
`\n` is a line break. Do not translate file names, `sa.ini`, key names or environment variables.

## Tone (English, and what translations should keep)

Short, plain, friendly, second person. Say what happened and what to do next. No "please", no "the launcher will", no
passive voice where "you" works, no jargon where a common word does. Sentence case. Errors: what went wrong in plain words,
then the fix. Buttons are verbs ("Build the game", "Choose your disc"), not "OK".

`python3 tools/i18n.py check` (a gate before every commit) also looks at the English: a label has at most 48 characters, a tooltip 80;
filler is refused ("simply", "easily", "allows you to", "please note", "this option lets ..."), and so is a tooltip that only repeats
its button. If the control already says it, write nothing. `text_baseline.txt` holds the texts from before this check: a line goes when
its text is fixed, and none may be added.

Fonts: the launcher's fonts cover Latin, Cyrillic and Greek scripts. Chinese, Japanese, Korean, Arabic, Hebrew and Indic
scripts need font support that is not there yet.

## The game's own menus

F2, F5, the toasts and the hints have their own files, `src/ui/lang/<code>.lang`, in the same format and with the same terms (use
the words of this folder's file for the same thing). They are looked up where the menus draw a text, so the English literal in the
code is the key and no `tr()` is needed; `python3 tools/i18n.py extract-game | check-game | stats-game` is the same tool for them
(docs/SETTINGS.md "Menu language"). A new language is one file in each folder.
