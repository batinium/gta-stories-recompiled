// The PC text table made fit for the console (src/core/text/gxt.h): tools/gxt_check.py builds and runs it.
//   gxt_check                      small tables made here
//   gxt_check PC.GXT [DISC.GXT]    also the player's own tables (read only, nothing is written)
#include "core/text/gxt.h"

#include <cstdio>
#include "util/file_io.h"

using namespace core::gxt;

static int g_fails = 0;
static void check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    g_fails += !ok;
}
static const std::string *keyText(const RawGxt &g, const std::string &table, uint32_t hash)
{
    for (const RawTable &t : g.tables)
        if (t.name == table)
            for (const auto &[h, s] : t.e)
                if (h == hash)
                    return &s;
    return nullptr;
}
static bool sorted(const RawGxt &g)
{
    for (const RawTable &t : g.tables)
        for (size_t i = 1; i < t.e.size(); ++i)
            if (t.e[i - 1].first >= t.e[i].first)
                return false;
    return true;
}

int main(int argc, char **argv)
{
    RawGxt pc, disc, back;
    pc.tables = {{"MAIN", {{0x90000000u, "Appuie sur ~k~~PED_SPRINT~ ou ~k~~SNEAK_ABOUT~."}, {5, "\x82t\x9E"}}}, {"INTRO1", {{7, "~k~~VEHICLE_ENTER_EXIT~"}}}};
    disc.tables = {{"MAIN", {{5, "summer"}, {6, "Memory card"}}}, {"INTRO1", {{7, "~t~"}}}};
    const std::string pcFile = writeGxt(pc), discFile = writeGxt(disc);
    std::string out, err;
    PcStats st;
    check(fromPc(pcFile) && !fromPc(discFile), "a PC table is told from a console table");
    check(pcToConsole(pcFile, discFile, out, st, err) && readGxt(out, back, err), "it converts and reads back");
    const std::string *a = keyText(back, "MAIN", 0x90000000u), *b = keyText(back, "INTRO1", 7), *c = keyText(back, "MAIN", 6), *d = keyText(back, "MAIN", 5);
    check(a && *a == "Appuie sur ~x~ ou (sneak about).", "buttons: known ones become console buttons, others a name");
    check(b && *b == "~t~", "a mission table is converted too");
    check(c && *c == "Memory card", "a text the PC table lacks comes from the disc");
    check(d && *d == "\x82t\x9E", "a text both have stays the language's own, accents untouched");
    check(st.mapped == 2 && st.generic == 1 && st.filled == 1 && sorted(back), "the counts, and the keys are sorted");
    out = "same";
    check(!pcToConsole(pcFile.substr(0, 60), discFile, out, st, err) && out == "same", "a damaged table is refused");
    check(pcToConsole(pcFile, "", out, st, err), "no disc table: converted without it");

    int m = 0, n = 0;
    const std::string one = "~q~ missions", two = "~h~~K~~w~ guns, ~O~ rockets", three = "stick or ~X~", swapped = "~X~ ok, ~T~ back";
    check(convertTokens("~k~~TOGGLE_SUBMISSIONS~ x", m, n) == "~C~ x", "without the console's line: the usual button");
    check(convertTokens("~k~~TOGGLE_SUBMISSIONS~ x", m, n, &one) == "~q~ x", "the console's line names another button: that one");
    check(convertTokens("~k~~VEHICLE_HORN~ a ~k~~PED_FIREWEAPON~", m, n, &two) == "~K~ a ~o~", "two buttons, one of them another");
    check(convertTokens("~k~~GO_LEFT~ ~k~~GO_RIGHT~ ~k~~PED_SPRINT~", m, n, &three) == "~<~ ~>~ ~x~", "fewer buttons in the console's line: the usual ones");
    check(convertTokens("~k~~VEHICLE_ENTER_EXIT~ ~k~~PED_SPRINT~", m, n, &swapped) == "~t~ ~x~", "another word order");
    check(convertTokens("~k~~bad~ ~k~~PED_SPRINT", m, n) == "~k~~bad~ ~k~~PED_SPRINT", "a broken token stays as it is");

    if (argc > 1)
    {
        const std::string mine = sa_util::readFile(argv[1]), english = argc > 2 ? sa_util::readFile(argv[2]) : std::string();
        RawGxt before, base, after;
        PcStats s;
        check(fromPc(mine) && readGxt(mine, before, err), "the PC file reads");
        check(pcToConsole(mine, english, out, s, err) && readGxt(out, after, err), "the PC file converts and reads back");
        std::printf("     %d buttons, %d written as a name, %d from the disc, %zu -> %zu bytes\n", s.mapped, s.generic, s.filled, mine.size(), out.size());
        check(!fromPc(out) && sorted(after) && after.tables.size() == before.tables.size(), "no PC button left, sorted, every table there");
        if (argc > 2 && readGxt(english, base, err))
        {
            bool all = true;
            for (const RawTable &t : base.tables)
                for (const auto &[h, text] : t.e)
                    all = all && keyText(after, t.name, h);
            int lines = 0, agree = 0;
            for (const RawTable &t : before.tables)
                for (const auto &[h, text] : t.e)
                    if (const std::string *theirs = text.find("~k~~") == std::string::npos ? nullptr : keyText(base, t.name, h))
                    {
                        std::vector<char> x = buttonsIn(*keyText(after, t.name, h)), y = buttonsIn(*theirs);
                        std::sort(x.begin(), x.end());
                        std::sort(y.begin(), y.end());
                        ++lines;
                        agree += x == y;
                    }
            std::printf("     %d of %d lines with prompts name exactly the disc's buttons\n", agree, lines);
            check(all, "every text of the disc's table has an entry");
            check(writeGxt(base).size() == english.size() && writeGxt(base).substr(0, 12 + base.tables.size() * 12) == english.substr(0, 12 + base.tables.size() * 12),
                  "the disc's own table, written again, has the same size and directory");
        }
    }
    std::printf("%d failure(s)\n", g_fails);
    return g_fails != 0;
}
