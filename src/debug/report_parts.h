// What a problem report of any game holds besides the game's own state: the last lines of stderr and the environment
// (src/game/sa_bugshot.cpp, games/bully/recorder.cpp).
#pragma once

#include <initializer_list>
#include <string>
#include <vector>

namespace sa_debug::report
{
    // Main thread, early in main(). When stderr is a file (a launcher's log, a test run), its tail is read when asked for;
    // otherwise (a terminal) on macOS / Linux stderr goes through a small line ring on its way to the terminal. `noRing`: why
    // there is to be no ring (it becomes logSource()), nullptr: a ring.
    void installLogTail(const char *noRing = nullptr);
    std::vector<std::string> logTail(size_t lines); // oldest first; any thread
    std::string logSource();                        // the file, or how the lines are taken

    // "  NAME=value" lines, sorted, of the variables that start with one of `prefixes`; "  (none)" without any
    std::string environmentText(std::initializer_list<const char *> prefixes);
}
