// [ios] The launcher shown before the game (docs/IOS.md): a UIKit view controller over the SDL window with the game switch
// (Vice City Stories / Liberty City Stories), each game's disc (choose or find one), its check, and Play. Adapted from gta-sa-ps2-recomp's src/ios/ios_launcher_legacy.mm (same author,
// GPL-3.0), without its mods page and "copy into the app" button. This repository's launcher/ is a desktop program, not a
// library an app can embed, so the phone build has this small screen instead.
#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#include <SDL3/SDL.h>

#include "disc/iso_image.h"
#include "ios/ios_touch.h"
#include "ios/ios_app.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace
{
    // The disc as the launcher shows it
    struct Disc
    {
        std::string path;
        std::string label;   // its name and size
        std::string status;  // what was found on it, or why it can't be used
        bool usable = false;
        NSURL *scoped = nil; // the picked file, its security-scoped access started (kept until the app ends)
    };

    // `elfName`: the boot executable of this app's game (known_games.h); the game checks its sha1 again at start
    void checkDisc(Disc &d, const std::string &elfName)
    {
        NSDictionary *attrs = [NSFileManager.defaultManager attributesOfItemAtPath:@(d.path.c_str()) error:nil];
        const double gb = attrs ? [attrs fileSize] / 1e9 : 0.0;
        char size[32];
        std::snprintf(size, sizeof(size), "  (%.2f GB)", gb);
        d.label = std::string(@(d.path.c_str()).lastPathComponent.UTF8String) + size;
        vcs::IsoImage iso;
        if (!iso.open(d.path))
        {
            d.status = "Can't open it: " + iso.error();
            d.usable = false;
            return;
        }
        vcs::IsoEntry entry;
        if (!iso.find(elfName, entry))
        {
            d.status = "Not the USA disc of this game (no " + elfName + " on it)";
            d.usable = false;
            return;
        }
        d.status = "USA disc (" + elfName + ")";
        d.usable = true;
    }

    // The game a disc file's name suggests (only used for an image that can't be opened yet): "vice" -> SLUS_215.90
    bool nameHints(const std::string &path, const std::string &elfName)
    {
        std::string lower = path;
        for (char &c : lower)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return lower.find(elfName == "SLUS_215.90" ? "vice" : "liberty") != std::string::npos;
    }

    // The first .iso in Documents (put there with the Files app or `tools/ios.py push-disc`) that is this game's disc
    std::string firstIsoInDocuments(const std::string &elfName)
    {
        NSString *docs = @(vcs_ios::documentsDir().c_str());
        for (NSString *name in [[NSFileManager.defaultManager contentsOfDirectoryAtPath:docs error:nil]
                                   sortedArrayUsingSelector:@selector(compare:)])
        {
            if (![name.pathExtension.lowercaseString isEqualToString:@"iso"])
                continue;
            const std::string path = [docs stringByAppendingPathComponent:name].UTF8String;
            vcs::IsoImage iso;
            vcs::IsoEntry entry;
            if (iso.open(path))
            {
                if (iso.find(elfName, entry))
                    return path;
            }
            else if (iso.error().find("incomplete") != std::string::npos && nameHints(path, elfName))
                return path; // a copy still running: it has no directory to look at, so its name says whose it is; the check says "incomplete"
        }
        return {};
    }

    Disc findDisc(const vcs_ios::LauncherGame &game)
    {
        Disc d;
        if (NSURL *url = vcs_ios::resolveDiscBookmark(game.id); url && [NSFileManager.defaultManager fileExistsAtPath:url.path])
        {
            d.path = url.path.UTF8String;
            d.scoped = url;
        }
        else if (std::string local = firstIsoInDocuments(game.elfName); !local.empty())
            d.path = local;
        if (d.path.empty())
        {
            d.status = "No disc yet: choose your " + game.title + " disc image (.iso)";
            return d;
        }
        checkDisc(d, game.elfName);
        return d;
    }
}

@interface VCSLauncher : UIViewController <UIDocumentPickerDelegate>
@property(nonatomic) BOOL play;
@property(nonatomic) NSInteger selected; // the game shown: an index into games
- (instancetype)initWithGames:(const std::vector<vcs_ios::LauncherGame> &)games;
- (const Disc &)discOfSelected;
- (const vcs_ios::LauncherGame &)gameSelected;
- (BOOL)playable;
@end

@implementation VCSLauncher
{
    std::vector<vcs_ios::LauncherGame> _games;
    std::vector<Disc> _discs; // one per game
    UISegmentedControl *_gameSwitch;
    UILabel *_titleLabel, *_discLabel, *_statusLabel, *_infoLabel;
    UIButton *_playButton, *_chooseButton, *_forgetButton;
    UISegmentedControl *_touchSwitch;
}

- (instancetype)initWithGames:(const std::vector<vcs_ios::LauncherGame> &)games
{
    if ((self = [super init]))
    {
        _games = games;
        for (const auto &g : _games)
            _discs.push_back(findDisc(g));
    }
    return self;
}

- (const Disc &)discOfSelected { return _discs[self.selected]; }
- (const vcs_ios::LauncherGame &)gameSelected { return _games[self.selected]; }
- (BOOL)playable { return _games[self.selected].built && _discs[self.selected].usable; }

- (UIButton *)button:(NSString *)title primary:(BOOL)primary action:(SEL)action
{
    UIButtonConfiguration *c = primary ? UIButtonConfiguration.filledButtonConfiguration : UIButtonConfiguration.grayButtonConfiguration;
    c.title = title;
    c.buttonSize = UIButtonConfigurationSizeLarge;
    c.cornerStyle = UIButtonConfigurationCornerStyleLarge;
    UIButton *b = [UIButton buttonWithConfiguration:c primaryAction:nil];
    [b addTarget:self action:action forControlEvents:UIControlEventTouchUpInside];
    return b;
}

- (UILabel *)label:(CGFloat)size weight:(UIFontWeight)weight
{
    UILabel *l = [UILabel new];
    l.font = [UIFont systemFontOfSize:size weight:weight];
    l.textColor = UIColor.whiteColor;
    l.numberOfLines = 0;
    l.textAlignment = NSTextAlignmentCenter;
    return l;
}

- (void)viewDidLoad
{
    [super viewDidLoad];
    self.overrideUserInterfaceStyle = UIUserInterfaceStyleDark; // light text and grey buttons on the dark background
    self.view.backgroundColor = [UIColor colorWithRed:0.06 green:0.07 blue:0.09 alpha:1];
    UILabel *app = [self label:32 weight:UIFontWeightBold];
    app.text = @"GTA Stories Recomp";
    UILabel *sub = [self label:15 weight:UIFontWeightRegular];
    sub.textColor = UIColor.secondaryLabelColor;
    sub.text = @"Your own discs, played natively. Nothing from a disc is copied.";
    NSMutableArray<NSString *> *names = [NSMutableArray array];
    for (const auto &g : _games)
        [names addObject:g.id == "vcs" ? @"Vice City Stories" : @"Liberty City Stories"];
    _gameSwitch = [[UISegmentedControl alloc] initWithItems:names];
    _gameSwitch.selectedSegmentIndex = self.selected;
    [_gameSwitch addTarget:self action:@selector(onGame) forControlEvents:UIControlEventValueChanged];
    _titleLabel = [self label:22 weight:UIFontWeightSemibold];
    _discLabel = [self label:20 weight:UIFontWeightSemibold];
    _statusLabel = [self label:16 weight:UIFontWeightRegular];
    _infoLabel = [self label:13 weight:UIFontWeightRegular];
    _infoLabel.textColor = UIColor.tertiaryLabelColor;
    _playButton = [self button:@"Play" primary:YES action:@selector(onPlay)];
    _chooseButton = [self button:@"Choose disc image…" primary:NO action:@selector(onChoose)];
    _forgetButton = [self button:@"Forget this disc" primary:NO action:@selector(onForget)];
    UILabel *touchLabel = [self label:13 weight:UIFontWeightRegular];
    touchLabel.textColor = UIColor.secondaryLabelColor;
    touchLabel.text = @"On-screen controls (Auto hides them when a controller is connected)";
    _touchSwitch = [[UISegmentedControl alloc] initWithItems:@[ @"Auto", @"On", @"Off" ]];
    _touchSwitch.selectedSegmentIndex = (NSInteger)vcs_ios::touchMode();
    [_touchSwitch addTarget:self action:@selector(onTouch) forControlEvents:UIControlEventValueChanged];
    UIStackView *buttons = [[UIStackView alloc] initWithArrangedSubviews:@[ _chooseButton, _forgetButton ]];
    buttons.axis = UILayoutConstraintAxisHorizontal;
    buttons.spacing = 12;
    UIStackView *stack = [[UIStackView alloc] initWithArrangedSubviews:@[ app, sub, _gameSwitch, _titleLabel, _discLabel,
                                                                          _statusLabel, _playButton, buttons, touchLabel, _touchSwitch, _infoLabel ]];
    stack.axis = UILayoutConstraintAxisVertical;
    stack.alignment = UIStackViewAlignmentCenter;
    stack.spacing = 18;
    [stack setCustomSpacing:28 afterView:sub];
    [stack setCustomSpacing:28 afterView:_statusLabel];
    stack.translatesAutoresizingMaskIntoConstraints = NO;
    [self.view addSubview:stack];
    UILayoutGuide *safe = self.view.safeAreaLayoutGuide;
    [NSLayoutConstraint activateConstraints:@[
        [stack.centerXAnchor constraintEqualToAnchor:safe.centerXAnchor],
        [stack.centerYAnchor constraintEqualToAnchor:safe.centerYAnchor],
        [stack.widthAnchor constraintLessThanOrEqualToAnchor:safe.widthAnchor multiplier:0.9],
        [_playButton.widthAnchor constraintGreaterThanOrEqualToConstant:260],
        [_gameSwitch.widthAnchor constraintGreaterThanOrEqualToConstant:380],
    ]];
    [self refresh];
}

- (void)refresh
{
    const vcs_ios::LauncherGame &game = _games[self.selected];
    const Disc &disc = _discs[self.selected];
    _titleLabel.text = @(game.title.c_str());
    _discLabel.text = disc.path.empty() ? @"No disc" : @(disc.label.c_str());
    if (!game.built) // the app has no code for this game: playing is impossible, the reason says what to do
    {
        _statusLabel.text = [NSString stringWithFormat:@"Not built into this app: %s", game.reason.c_str()];
        _statusLabel.textColor = UIColor.systemOrangeColor;
    }
    else
    {
        _statusLabel.text = @(disc.status.c_str());
        _statusLabel.textColor = disc.usable ? UIColor.systemGreenColor : UIColor.systemOrangeColor;
    }
    _playButton.enabled = [self playable];
    _forgetButton.hidden = disc.scoped == nil;
    const double mem = vcs_ios::availableMemoryMb(); // 0 in the simulator (no limit there)
    NSString *memText = mem > 0 ? [NSString stringWithFormat:@"Memory the system allows this app now: %.1f GB.", mem / 1024.0]
                                : @"Memory limit: none reported (simulator).";
    _infoLabel.text = [NSString stringWithFormat:@"Saves and settings stay in this app (deleting the app deletes them). "
                                                  "Files app: On My iPhone / iPad > %@ holds vcs.ini, the logs and env.txt.\n%@",
                                                 [NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleDisplayName"], memText];
}

- (void)onTouch
{
    vcs_ios::setTouchMode((vcs_ios::TouchMode)_touchSwitch.selectedSegmentIndex);
}

- (void)onGame
{
    self.selected = _gameSwitch.selectedSegmentIndex;
    [self refresh];
}

- (void)setDisc:(Disc)d
{
    Disc &mine = _discs[self.selected];
    if (mine.scoped && mine.scoped != d.scoped)
        [mine.scoped stopAccessingSecurityScopedResource];
    mine = d;
    [self refresh];
}

- (void)onPlay { self.play = YES; }

- (void)onChoose
{
    NSMutableArray<UTType *> *types = [NSMutableArray array];
    if (UTType *iso = [UTType typeWithFilenameExtension:@"iso"])
        [types addObject:iso];
    [types addObject:UTTypeDiskImage];
    [types addObject:UTTypeData]; // some providers don't type .iso files
    UIDocumentPickerViewController *picker = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:types asCopy:NO];
    picker.delegate = self;
    picker.allowsMultipleSelection = NO;
    [self presentViewController:picker animated:YES completion:nil];
}

- (void)onForget
{
    vcs_ios::forgetDiscBookmark(_games[self.selected].id);
    [self setDisc:findDisc(_games[self.selected])];
}

- (void)documentPicker:(UIDocumentPickerViewController *)controller didPickDocumentsAtURLs:(NSArray<NSURL *> *)urls
{
    NSURL *url = urls.firstObject;
    if (!url)
        return;
    if (![url startAccessingSecurityScopedResource])
        std::fprintf(stderr, "[ios] picked disc: no security-scoped access to %s\n", url.path.UTF8String);
    const vcs_ios::LauncherGame &game = _games[self.selected];
    Disc d;
    d.path = url.path.UTF8String;
    d.scoped = url;
    checkDisc(d, game.elfName);
    // the other game's disc picked here: say so (and keep nothing); a disc for this game is kept as its bookmark
    if (!d.usable)
    {
        const std::string other = vcs_ios::detectGame(d.path);
        if (!other.empty() && other != game.id)
            d.status = "That is the other game's disc: switch the game above, then choose it.";
    }
    else
        vcs_ios::saveDiscBookmark(game.id, url);
    [self setDisc:d];
}

- (const Disc &)discAt:(size_t)i { return _discs[i]; }
@end

namespace vcs_ios
{
    bool runLauncher(const std::vector<LauncherGame> &games, const std::string &initialGame, bool autoplay,
                     std::string &chosenGame, std::string &discPath)
    {
        SDL_Window *window = SDL_CreateWindow("GTA Stories Recomp", 0, 0, SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY);
        if (!window)
        {
            std::fprintf(stderr, "[ios] launcher window: %s\n", SDL_GetError());
            return false;
        }
        UIWindow *ui = (__bridge UIWindow *)SDL_GetPointerProperty(SDL_GetWindowProperties(window),
                                                                    SDL_PROP_WINDOW_UIKIT_WINDOW_POINTER, nullptr);
        VCSLauncher *launcher = [[VCSLauncher alloc] initWithGames:games];
        launcher.selected = 0;
        for (size_t i = 0; i < games.size(); ++i)
            if (games[i].id == initialGame)
                launcher.selected = static_cast<NSInteger>(i);
        UIViewController *root = ui.rootViewController;
        [root addChildViewController:launcher];
        launcher.view.frame = root.view.bounds;
        launcher.view.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
        [root.view addSubview:launcher.view];
        [launcher didMoveToParentViewController:root];
        for (size_t i = 0; i < games.size(); ++i)
        {
            const Disc &d = [launcher discAt:i];
            std::fprintf(stderr, "[ios] launcher: %s %s: %s - %s\n", games[i].id.c_str(), games[i].built ? "built" : "NOT built",
                         d.path.empty() ? "(no disc)" : d.path.c_str(), games[i].built ? d.status.c_str() : games[i].reason.c_str());
        }

        bool quit = false;
        if (autoplay && [launcher playable]) // env.txt VCS_IOS_AUTOPLAY: press Play (tests that go through the launcher)
            launcher.play = YES;
        else if (autoplay)
            std::fprintf(stderr, "[ios] autoplay: %s can't be played (not built, or no usable disc)\n",
                         launcher.gameSelected.id.c_str());
        while (!launcher.play && !quit)
        {
            SDL_Event e;
            while (SDL_PollEvent(&e))
                if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_TERMINATING)
                    quit = true;
            SDL_Delay(16);
        }
        chosenGame = launcher.gameSelected.id;
        discPath = launcher.discOfSelected.path;
        static NSURL *keep = nil; // the picked disc's access stays open: the game reads it until the app ends
        keep = launcher.discOfSelected.scoped;
        [launcher willMoveToParentViewController:nil];
        [launcher.view removeFromSuperview];
        [launcher removeFromParentViewController];
        SDL_DestroyWindow(window);
        return !quit;
    }
}
