// See text_share.h. The system's share menu (NSSharingServicePicker). Its services take the invite as plain text, so a chat gets a
// message that can be copied. AirDrop does not (canPerformWithItems: says no to a string, yes to a file), so the menu gets an
// AirDrop entry of ours that sends the same text as a file.
#include "text_share.h"

#include "system.h"
#include "util/env.h"

#include <filesystem>
#include <fstream>

#import <AppKit/AppKit.h>

namespace fs = std::filesystem;

namespace
{
    // the file AirDrop sends, in a folder of its own; gone with the launcher at the latest
    struct SharedFile
    {
        fs::path folder;
        ~SharedFile() { remove(); }
        void remove()
        {
            std::error_code ec;
            if (!folder.empty())
                fs::remove_all(folder, ec);
            folder.clear();
        }
        fs::path write(const std::string &text, const std::string &name)
        {
            remove();
            std::error_code ec;
            const fs::path f = fs::temp_directory_path(ec) / ("sa-invite-" + std::to_string(launcher::processId()));
            fs::create_directories(f, ec);
            folder = f;
            std::ofstream out(f / name, std::ios::binary);
            out << text << "\n";
            return out ? f / name : fs::path();
        }
    } g_file;

    NSURL *fileUrl(const fs::path &p) { return [NSURL fileURLWithPath:[NSString stringWithUTF8String:p.c_str()]]; } // dup-ok: system_macos.mm's is local to it
}

@interface SATextShare : NSObject <NSSharingServicePickerDelegate, NSSharingServiceDelegate>
@property(copy) NSString *text;
@property(copy) NSString *fileName;
@property(strong) NSSharingServicePicker *picker;
@property(strong) NSSharingService *airDrop;
@end

@implementation SATextShare
- (NSArray<NSSharingService *> *)sharingServicePicker:(NSSharingServicePicker *)picker
                              sharingServicesForItems:(NSArray *)items
                              proposedSharingServices:(NSArray<NSSharingService *> *)proposed
{
    NSSharingService *real = [NSSharingService sharingServiceNamed:NSSharingServiceNameSendViaAirDrop];
    if (!real || [real canPerformWithItems:items]) // no AirDrop here, or a system whose AirDrop takes text after all
        return proposed;
    self.airDrop = real;
    real.delegate = self;
    __weak SATextShare *me = self;
    NSSharingService *ours = [[NSSharingService alloc] initWithTitle:real.title
                                                               image:real.image
                                                      alternateImage:real.alternateImage
                                                             handler:^{
                                                                 SATextShare *s = me;
                                                                 const fs::path file = s ? g_file.write(s.text.UTF8String, s.fileName.UTF8String) : fs::path();
                                                                 if (!file.empty())
                                                                     [s.airDrop performWithItems:@[ fileUrl(file) ]];
                                                             }];
    return [@[ ours ] arrayByAddingObjectsFromArray:proposed];
}
- (void)sharingService:(NSSharingService *)service didShareItems:(NSArray *)items { g_file.remove(); }
- (void)sharingService:(NSSharingService *)service didFailToShareItems:(NSArray *)items error:(NSError *)error { g_file.remove(); } // (also: cancelled)
@end

namespace launcher
{
    bool shareText(const std::string &text, const std::string &fileName, float x, float y, float w, float h)
    {
        @autoreleasepool
        {
            static SATextShare *share = nil; // the menu's delegate is not kept by it
            share = [[SATextShare alloc] init];
            share.text = [NSString stringWithUTF8String:text.c_str()];
            share.fileName = [NSString stringWithUTF8String:fileName.c_str()];
            if (const std::string to = sa_env::strOr("SA_LAUNCHER_TEST_SHARE"); !to.empty())
            { // a check: what the menu would get and what AirDrop would send goes to a file, no menu opens
                NSArray<NSSharingService *> *services = [share sharingServicePicker:(NSSharingServicePicker *_Nonnull)nil sharingServicesForItems:@[ share.text ]
                                                            proposedSharingServices:@[]];
                const fs::path file = g_file.write(text, fileName);
                std::ofstream out(to, std::ios::binary);
                out << text << "\n--file " << file.filename().string() << "\n" << std::ifstream(file).rdbuf();
                out << "--airdrop " << (services.count ? "ours" : "none") << " takes-file "
                    << (share.airDrop && [share.airDrop canPerformWithItems:@[ fileUrl(file) ]] ? 1 : 0) << "\n";
                return bool(out);
            }
            NSWindow *window = [NSApp mainWindow] ?: [NSApp keyWindow];
            NSView *view = window.contentView;
            if (!view)
                return false;
            const CGFloat scale = window.backingScaleFactor;
            NSRect at = NSMakeRect(x / scale, y / scale, w / scale, h / scale); // from the top
            if (!view.isFlipped)
                at.origin.y = view.bounds.size.height - at.origin.y - at.size.height;
            share.picker = [[NSSharingServicePicker alloc] initWithItems:@[ share.text ]];
            share.picker.delegate = share;
            [share.picker showRelativeToRect:at ofView:view preferredEdge:NSMinYEdge];
            return true;
        }
    }
}
