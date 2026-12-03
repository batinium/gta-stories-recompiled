// [ios] The log and env.txt (ios_app.h): stdout / stderr copied to Documents/logs/game.log, switches read from
// Documents/env.txt before the game starts (as Android's). Adapted from gta-sa-ps2-recomp's src/ios/ios_env.mm (same
// author, GPL-3.0).
#import <Foundation/Foundation.h>

#include "ios/ios_app.h"

#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>

namespace vcs_ios
{
    double freeDiskGb()
    {
        NSDictionary *fs = [NSFileManager.defaultManager attributesOfFileSystemForPath:@(documentsDir().c_str()) error:nil];
        return fs ? [fs[NSFileSystemFreeSize] doubleValue] / 1e9 : 0.0;
    }

    void startLog()
    {
        const std::string logs = documentsDir() + "/logs";
        [NSFileManager.defaultManager createDirectoryAtPath:@(logs.c_str()) withIntermediateDirectories:YES attributes:nil error:nil];
        const std::string path = logs + "/game.log";
        std::rename(path.c_str(), (logs + "/game.previous.log").c_str());
        FILE *file = std::fopen(path.c_str(), "w");
        if (!file)
            return;
        // stdout and stderr into one pipe; a thread copies it to the file and to the console it had before
        int fds[2];
        if (pipe(fds) != 0)
        {
            std::fclose(file);
            return;
        }
        const int console = dup(STDERR_FILENO);
        std::fflush(stdout);
        std::fflush(stderr);
        dup2(fds[1], STDOUT_FILENO);
        dup2(fds[1], STDERR_FILENO);
        close(fds[1]);
        setvbuf(stdout, nullptr, _IOLBF, 0);
        setvbuf(stderr, nullptr, _IONBF, 0);
        std::thread([rd = fds[0], file, console] {
            char buf[4096];
            for (;;)
            {
                const ssize_t n = read(rd, buf, sizeof(buf));
                if (n <= 0)
                    break;
                std::fwrite(buf, 1, static_cast<size_t>(n), file);
                std::fflush(file);
                if (console >= 0)
                    (void)write(console, buf, static_cast<size_t>(n));
            }
        }).detach();
    }

    // Documents/env.txt: NAME=value a line, # comments; a name already in the environment is left as it is (as Android's)
    void loadEnvFile()
    {
        std::FILE *f = std::fopen((documentsDir() + "/env.txt").c_str(), "r");
        if (!f)
            return;
        char line[512];
        while (std::fgets(line, sizeof(line), f))
        {
            std::string s(line);
            while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' '))
                s.pop_back();
            const size_t eq = s.find('=');
            if (s.empty() || s[0] == '#' || eq == std::string::npos || eq == 0)
                continue;
            const std::string name = s.substr(0, eq), value = s.substr(eq + 1);
            if (std::getenv(name.c_str()))
            {
                std::fprintf(stderr, "[ios] env.txt: %s already set, kept\n", name.c_str());
                continue;
            }
            setenv(name.c_str(), value.c_str(), 1);
            std::fprintf(stderr, "[ios] env.txt: %s=%s\n", name.c_str(), value.c_str());
        }
        std::fclose(f);
    }
}
