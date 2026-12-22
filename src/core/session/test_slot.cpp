// [core] Test slots: hidden runs (PS2X_HIDDEN=1) are the agents' and the tools' way to test; many at once make the
// machine unusable (load 90+ with five parallel survey games). A hidden run therefore waits for one of SA_GAME_SLOTS
// (default 4) flock slots in /tmp/sa_slots before it starts, runs at a lower priority, and frees the slot when it exits
// (the OS drops the lock even for a killed process). Same slot files as tools/slots.py. PS2X_NO_SLOT=1 skips it.
#if !defined(_WIN32) && !defined(__ANDROID__)
#include <cstdio>
#include "util/env.h" // environment switches: the one parser (docs/HELPERS.md)
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <ctime>
#include <string>
#include <sys/file.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
    __attribute__((constructor)) void takeTestSlot()
    {
        if (!sa_env::flagExact("PS2X_HIDDEN", false) || sa_env::flagExact("PS2X_NO_SLOT", false))
            return;
        int n = 4; // [sa] 4 game slots (15-core machine); SA_GAME_SLOTS overrides
        if (const int e = sa_env::intOr("SA_GAME_SLOTS", 0); e > 0)
            n = e;
        const char *dir = sa_env::nonEmpty("SA_SLOT_DIR");
        const std::string d = dir ? dir : "/tmp/sa_slots";
        mkdir(d.c_str(), 0777);
        const std::time_t start = std::time(nullptr);
        std::time_t lastNote = 0;
        for (;;)
        {
            for (int i = 0; i < n; ++i)
            {
                const std::string p = d + "/game." + std::to_string(i);
                const int fd = open(p.c_str(), O_RDWR | O_CREAT, 0666);
                if (fd < 0)
                    continue;
                if (flock(fd, LOCK_EX | LOCK_NB) == 0)
                {
                    char line[64];
                    const int len = std::snprintf(line, sizeof line, "%d hidden game\n", static_cast<int>(getpid()));
                    if (ftruncate(fd, 0) == 0 && len > 0)
                        (void)!write(fd, line, static_cast<size_t>(len));
                    setpriority(PRIO_PROCESS, 0, 5); // below the user's own game and the build tools
                    if (lastNote != 0)
                        std::fprintf(stderr, "[slots] game slot %d after %d s\n", i, static_cast<int>(std::time(nullptr) - start));
                    return; // fd stays open for the life of the process
                }
                close(fd);
            }
            if (std::time(nullptr) - lastNote >= 30)
            {
                std::fprintf(stderr, "[slots] waiting for a free game slot (%d in use)...\n", n);
                lastNote = std::time(nullptr);
            }
            usleep(500 * 1000);
        }
    }
}
#endif
