// The in-game menus' language (src/ui/gametext.h, src/util/langfile.h): the file format, which language is chosen, the lookup
// with its English fallback, patterns, tagged texts (English for logs, the language for the screen), the search that finds both
// words, and the value the F2 setting stores. Plain C++: no Dear ImGui, no game. tools/gametext_check.py builds and runs it.
#include "ui/gametext.h"
#include "util/langfile.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

namespace ui::gametext
{
    // the test's own files stand in for the generated ones
    static const char *kDe =
        "# German\n@code de\n@name Deutsch\nSave\tSpeichern\nRender scale: {0}\tRenderskala: {0}\n"
        "Saved to {0} ({1})\t{1}: gespeichert in {0}\nDisplay\tAnzeige\nOn\tEin\nLine one\\nLine two\tErste Zeile\\nZweite Zeile\n"
        "{0} mod\t{0} Mod\n{0} mods\t{0} Mods\nbad line without a tab\n";
    static const char *kTr = "@code tr\n@name T\xC3\xBCrk\xC3\xA7" "e\nSave\tKaydet\n";
    static const char *kPt = "@code pt-BR\n@name Portugu\xC3\xAAs (Brasil)\nSave\tSalvar\n";
    const EmbeddedLang kEmbedded[] = {{kDe}, {kTr}, {kPt}, {""}};
    const int kEmbeddedCount = 3;
}

namespace
{
    int g_fail = 0;
    void check(bool ok, const char *what)
    {
        if (!ok)
        {
            ++g_fail;
            std::printf("FAIL: %s\n", what);
        }
    }
    std::string asText(const std::string &s) { return s; }
    std::string asText(const char *s) { return s; }
    std::string asText(unsigned long n) { return std::to_string(n); }
    std::string asText(int n) { return std::to_string(n); }
    template <class A, class B>
    void eq(const A &a, const B &b, const char *what)
    {
        if (!(a == b))
        {
            ++g_fail;
            std::printf("FAIL: %s (got '%s', want '%s')\n", what, asText(a).c_str(), asText(b).c_str());
        }
    }
}

int main()
{
    namespace gt = ui::gametext;
    // ---- the parser (shared with the launcher) ----
    {
        const sa_lang::Catalog c = sa_lang::parseLang("# c\n@code es\n@name Espa\xC3\xB1ol\nA\tB\nNo tab here\nEmpty\t\nTab\\tsep\tx\\ty\n\r\n");
        eq(c.info.code, "es", "code");
        eq(c.info.name, "Espa\xC3\xB1ol", "name");
        eq(c.lines.size(), size_t(2), "two usable lines (a line without a tab and an empty translation are dropped)");
        eq(c.lines.at("A"), "B", "A");
        eq(c.lines.at("Tab\tsep"), "x\ty", "escapes");
        eq(sa_lang::fillValues("{1} before {0}", {"a", "b"}), "b before a", "fill reorders");
        eq(sa_lang::fillValues("{0} {} {2}", {"a", "b"}), "a a {2}", "fill: {} counts on by itself, a missing value stays");
    }
    // ---- "@beta" and Java's old code for Indonesian ----
    {
        std::vector<sa_lang::Catalog> all;
        sa_lang::addCatalog(all, sa_lang::parseLang("@code id\n@name Bahasa Indonesia\n@beta 1\nA\tB\n"));
        sa_lang::addCatalog(all, sa_lang::parseLang("@code it\n@name Italiano\n@beta 0\nA\tB\n"));
        sa_lang::addCatalog(all, sa_lang::parseLang("@code de\n@name Deutsch\nA\tB\n"));
        check(all[0].info.beta && !all[1].info.beta && !all[2].info.beta, "@beta 1 marks a language, 0 or no line does not");
        check(sa_lang::pickLang(all, "system", "in-ID") == &all[0], "in-ID picks id");
        check(sa_lang::pickLang(all, "", "in") == &all[0], "in picks id");
        check(sa_lang::pickLang(all, "", "it-IT") == &all[1], "it-IT picks it");
        check(!sa_lang::pickLang(all, "", "ja"), "a language without a file: none (English)");
    }
    // ---- which language ----
    gt::init("");
    check(gt::languages().size() == 4, "English first, then the three files");
    eq(gt::languages()[0].code, "en", "English first");
    gt::setSources("", "en-US");
    check(gt::english(), "system English: English");
    gt::setSources("", "de-AT");
    eq(gt::codeInUse(), "de", "de-AT picks de");
    gt::setSources("system", "pt_PT");
    eq(gt::codeInUse(), "pt-BR", "pt picks the regional file");
    gt::setSources("tr", "de");
    eq(gt::codeInUse(), "tr", "the launcher's choice wins over the system");
    gt::choose("de");
    eq(gt::codeInUse(), "de", "a fixed language wins over the launcher");
    gt::choose("xx");
    check(gt::english(), "an unknown fixed language is English");
    gt::choose("");
    eq(gt::codeInUse(), "tr", "empty = as in the launcher again");
    gt::setSources("", "de");
    gt::choose("");
    // ---- lookup and fallback ----
    eq(gt::tr("Save"), "Speichern", "literal");
    const std::string saveKey = "Save";
    eq(gt::tr(saveKey), "Speichern", "string");
    eq(gt::tr("Never heard of it"), "Never heard of it", "missing text: English");
    const std::string never = "Never heard of it";
    eq(gt::tr(never), "Never heard of it", "missing text (string): English");
    eq(gt::tr("Line one\nLine two"), "Erste Zeile\nZweite Zeile", "a text with a line break");
    check(&gt::tr("Save") == &gt::tr("Save"), "a literal's answer is the same object (cached)");
    const std::string keep = "Display";
    check(&gt::tr(keep) != &keep, "a known text answers the language's line");
    const std::string unknown = "Not in the file";
    check(&gt::tr(unknown) == &unknown, "an unknown text answers the argument itself (no copy)");
    eq(gt::trs("Display"), "Anzeige", "by value");
    // ---- patterns ----
    eq(gt::trf("Render scale: {0}", {"2x"}), "Renderskala: 2x", "pattern");
    eq(gt::trf("Saved to {0} ({1})", {"x.png", "Screenshot"}), "Screenshot: gespeichert in x.png", "pattern, words in another order");
    eq(gt::trf("Not translated {0}", {"7"}), "Not translated 7", "pattern without a line: English");
    eq(gt::trn("{0} mod", "{0} mods", 1), "1 Mod", "one");
    eq(gt::trn("{0} mod", "{0} mods", 3), "3 Mods", "other");
    // ---- tagged texts: English for logs, the language on the screen ----
    {
        const std::string t = gt::tagged("Render scale: {0}", {"2x"});
        eq(gt::plainText(t), "Render scale: 2x", "plain");
        eq(gt::tr(t), "Renderskala: 2x", "tagged shown in German");
        const std::string v = gt::tagged("{0}: {1}", {"Display", "On"});
        eq(gt::plainText(v), "Display: On", "plain values");
        eq(gt::tr(v), "Anzeige: Ein", "a value that is a known text is translated, a name is not");
        eq(gt::plainText("no tag"), "no tag", "plain on a plain string");
        eq(gt::trs(gt::tagged("Weird {0}", {"Display"})), "Weird Anzeige", "pattern missing, value known");
        const std::string help = "car\n" + gt::tagged("Render scale: {0}", {"2x"}) + "\n\n" + gt::tagged("Display", {}) + ".";
        eq(gt::plainText(help), "car\nRender scale: 2x\n\nDisplay.", "several in one text: plain");
        eq(gt::trs(help), "car\nRenderskala: 2x\n\nAnzeige.", "several in one text: shown in German");
        const std::string nested = gt::tagged("{0}: {1}", {"Display", gt::tagged("Render scale: {0}", {"On"})});
        eq(gt::plainText(nested), "Display: Render scale: On", "a tagged value: plain");
        eq(gt::trs(nested), "Anzeige: Renderskala: Ein", "a tagged value: shown in German");
        check(gt::matchesText(v, "anzeige: ein") && gt::matchesText(v, "display: on"), "search in a tagged text");
    }
    // ---- one buffer, two texts: the address is the same, the second text must not show the first one's translation ----
    {
        char title[16] = "Display";
        eq(gt::tr(static_cast<const char *>(title)), "Anzeige", "buffer: first text");
        title[0] = 'O', title[1] = 'n', title[2] = 0;
        eq(gt::tr(static_cast<const char *>(title)), "Ein", "buffer: second text at the same address");
    }
    // ---- search: finds the word the player sees and the English one ----
    check(gt::matchesText("Display", "anzeige"), "search: translated word");
    check(gt::matchesText("Display", "display"), "search: English word");
    check(gt::matchesText("Display", "play"), "search: part of the English word");
    check(!gt::matchesText("Display", "xyz"), "search: no match");
    check(gt::matchesText("Display", ""), "search: empty finds everything");
    // ---- English: nothing changes, nothing is allocated for a lookup ----
    gt::choose("en");
    check(gt::english(), "English chosen");
    eq(gt::tr("Save"), "Save", "English literal");
    check(&gt::tr(unknown) == &unknown, "English: the argument itself");
    eq(gt::trs(gt::tagged("Render scale: {0}", {"2x"})), "Render scale: 2x", "English tagged");
    check(gt::matchesText("Display", "display") && !gt::matchesText("Display", "anzeige"), "English search");
    // ---- the setting's value for a code ----
    {
        const int de = gt::valueForCode("de"), tr = gt::valueForCode("tr"), pt = gt::valueForCode("pt-BR");
        check(de > 0 && tr > 0 && pt > 0 && de != tr && tr != pt && de != pt, "values are positive and differ");
        eq(gt::valueForCode("PT_br"), pt, "a code in another spelling gives the same value");
        eq(gt::codeForValue(de), "de", "codeOf");
        eq(gt::codeForValue(0), "", "0 = as in the launcher");
        eq(gt::codeForValue(12345), "", "unknown value");
        eq(gt::valueForCode(""), 0, "no code = 0");
    }
    // ---- misses are only collected while tracing ----
    gt::choose("de");
    gt::traceMisses(true);
    const std::string seen = "Seen but missing";
    gt::tr(seen);
    check(!gt::misses().empty() && gt::misses()[0] == "Seen but missing", "a miss is noted while tracing");
    gt::traceMisses(false);
    check(gt::misses().empty(), "tracing off forgets them");
    std::printf(g_fail ? "gametext_check: %d FAILED\n" : "gametext_check: ok\n", g_fail);
    return g_fail ? 1 : 0;
}
