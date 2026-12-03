// [ios] The app shell (ios_app.h): the app's folders, the memory it may use, and the picked disc's bookmark. The launcher
// screen is ios_launcher.mm. Adapted from gta-sa-ps2-recomp's src/ios/ios_app.mm (same author, GPL-3.0).
//
// The disc image is never copied: the document picker opens it in place (iCloud Drive, On My iPad, a USB drive) and a
// security-scoped bookmark to it (one per game) is kept in Library/Application Support/GTAStoriesRecomp, so it is found
// again at the next start. A disc in the app's Documents folder (put there with the Files app or `tools/ios.py push-disc`) is used when no
// disc was picked.
#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>

#include "disc/iso_image.h"
#include "disc/known_games.h"
#include "ios/ios_app.h"

#include <os/proc.h>

#include <cstdio>
#include <cstdlib>
#include <string>

namespace
{
    std::string ensureDir(NSSearchPathDirectory which, NSString *sub)
    {
        NSURL *url = [NSFileManager.defaultManager URLsForDirectory:which inDomains:NSUserDomainMask].firstObject;
        if (sub)
            url = [url URLByAppendingPathComponent:sub isDirectory:YES];
        [NSFileManager.defaultManager createDirectoryAtURL:url withIntermediateDirectories:YES attributes:nil error:nil];
        return url.path.UTF8String;
    }
}

namespace vcs_ios
{
    std::string documentsDir()
    {
        static const std::string dir = ensureDir(NSDocumentDirectory, nil);
        return dir;
    }

    std::string supportDir()
    {
        static const std::string dir = ensureDir(NSApplicationSupportDirectory, @"GTAStoriesRecomp");
        return dir;
    }

    double availableMemoryMb() { return static_cast<double>(os_proc_available_memory()) / (1024.0 * 1024.0); }

    std::string discBookmarkPath(const std::string &gameId) { return supportDir() + "/disc-" + gameId + ".bookmark"; }

    NSURL *resolveDiscBookmark(const std::string &gameId)
    {
        const std::string file = discBookmarkPath(gameId);
        NSData *data = [NSData dataWithContentsOfFile:@(file.c_str())];
        if (!data)
            return nil;
        BOOL stale = NO;
        NSError *err = nil;
        NSURL *url = [NSURL URLByResolvingBookmarkData:data options:0 relativeToURL:nil bookmarkDataIsStale:&stale error:&err];
        if (!url)
        {
            std::fprintf(stderr, "[ios] %s disc bookmark: %s\n", gameId.c_str(), err.localizedDescription.UTF8String);
            return nil;
        }
        if (![url startAccessingSecurityScopedResource])
            std::fprintf(stderr, "[ios] %s disc bookmark: no access to %s (picked again?)\n", gameId.c_str(), url.path.UTF8String);
        if (stale) // moved or renamed: renewed while access is open
        {
            NSData *fresh = [url bookmarkDataWithOptions:0 includingResourceValuesForKeys:nil relativeToURL:nil error:nil];
            [fresh writeToFile:@(file.c_str()) atomically:YES];
        }
        return url;
    }

    bool saveDiscBookmark(const std::string &gameId, NSURL *url)
    {
        NSError *err = nil;
        NSData *bookmark = [url bookmarkDataWithOptions:0 includingResourceValuesForKeys:nil relativeToURL:nil error:&err];
        if (!bookmark)
        {
            std::fprintf(stderr, "[ios] %s disc bookmark not saved: %s\n", gameId.c_str(), err.localizedDescription.UTF8String);
            return false;
        }
        return [bookmark writeToFile:@(discBookmarkPath(gameId).c_str()) atomically:YES];
    }

    void forgetDiscBookmark(const std::string &gameId)
    {
        [NSFileManager.defaultManager removeItemAtPath:@(discBookmarkPath(gameId).c_str()) error:nil];
    }

    std::string detectGame(const std::string &discPath)
    {
        vcs::IsoImage iso;
        if (!iso.open(discPath))
            return {};
        for (const vcs::disc::KnownGame *game : vcs::disc::kKnownGames)
        {
            vcs::IsoEntry entry;
            if (iso.find(game->elfName, entry))
                return game->id;
        }
        return {};
    }
}
