// Runs one program with text on its standard input and reads its standard output (header + spawn.cpp, standard C++ and the
// platform's process calls). For a secret that must reach a program without touching a command line, an environment variable
// or a file: curl's configuration (util/https.cpp) and `secret-tool store` (the token store). BLOCKING: a worker thread only.
// The program: an absolute path is used as it is (nothing else is tried), a plain name is searched on PATH (on Windows: the
// system's search order, which starts with the program's own folder, so give a full path for anything that matters); its standard error is discarded. No shell is involved. On Windows the arguments are quoted
// into one command line, so they must be fixed words (never user text).
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace sa_spawn
{
    struct Output
    {
        std::string bytes;
        bool spawned = false;   // the program started
        bool tooLarge = false;  // more than maxOut bytes came: the program was killed
        bool cancelled = false; // `cancel` turned true: killed
        bool timedOut = false;  // still running after timeoutSeconds + 3: killed
        int exitCode = -1;
    };
    // `stdinText` goes in whole, then the input is closed. The caller wipes it afterwards (https.h wipe).
    Output run(const std::vector<std::string> &args, const std::string &stdinText, size_t maxOut, int timeoutSeconds, const std::atomic<bool> *cancel = nullptr);

    // A program that is fed through its standard input for as long as it runs (the recording's ffmpeg), or simply waited for. No
    // shell either: cmd.exe, which popen() and system() use on Windows, takes the first and the last quote off a line that has
    // more than two, so a quoted program with a quoted file after it was never found. Paths with spaces and any letters are fine
    // here; on Windows an argument may hold no quote and not end in a backslash. One thread at a time.
    class Fed
    {
    public:
        Fed() = default;
        Fed(const Fed &) = delete;
        Fed &operator=(const Fed &) = delete;
        ~Fed() { finish(); }
        // args[0]: the program's full path. Its output and messages go to the file `log` (UTF-8 path, emptied first).
        bool start(const std::vector<std::string> &args, const std::string &log);
        // all of it, waiting while the program is busy; false: it has ended or takes nothing more
        bool write(const void *data, size_t size);
        // the input closed, the program's end waited for; its exit code (-1: it was not running)
        int finish();

    private:
        intptr_t m_process = 0, m_input = -1; // Windows: handles; elsewhere: the process id and a file descriptor
    };
}
