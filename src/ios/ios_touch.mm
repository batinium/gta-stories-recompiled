// [ios] The on-screen controls' UIKit overlay (docs/IOS.md "Touch controls", ios_touch.h). A transparent full-window view over
// the game's window that draws a PS2 pad (CoreGraphics) and turns several fingers at once into the virtual pad and camera
// drags of the state Android's overlay shares (src/android/touch_controls.h; platform_sdl3.cpp merges it with a real
// controller's). It follows android/.../TouchControls.java: the layout (landscape, and a handheld's below the picture on an
// upright screen), the floating left stick, the D-pad's eight ways, fingers sliding between buttons, the right half as the
// mouse camera, what hides while a game menu is open, the accelerator lock and AIM latches, and the vehicle pedal rule
// (commit ee9f8eb: the diamond keeps its shape, with pad.pedals on the on-screen cross / square press R2 / L2).
//
// Not in v1 (docs/IOS.md "Remaining work"): the gestures (double-tap fire, two-finger aim, weapon swipe),
// the gyro, button remap, the side panel, fast forward, the look latch, sprint toggle, L3 / R3, the floating right stick.
//
// Threads: UIKit work is on the main thread (the display link, the touch methods; the game's host frame only asks for the
// install); the pad state is atomics (touch_controls.cpp) the game thread reads.
#import <UIKit/UIKit.h>

#include "ios/ios_touch.h"

#include "ios/ios_app.h"

#include "android/touch_controls.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace
{
    using vcs_android::STATE_IN_VEHICLE;

    // platform::GamepadButton as bits (the Java view's constants); L2 / R2 are the triggers, sent as axes
    constexpr int CROSS = 1, CIRCLE = 1 << 1, SQUARE = 1 << 2, TRIANGLE = 1 << 3, SELECT = 1 << 4, START = 1 << 5,
                  L3 = 1 << 6, L1 = 1 << 8, R1 = 1 << 9, UP = 1 << 10, DOWN = 1 << 11, LEFT = 1 << 12,
                  RIGHT = 1 << 13, L2 = 1 << 14, R2 = 1 << 15;
    constexpr int PAD_BUTTONS = (1 << 14) - 1;

    enum Kind { BUTTON = 0, STICK = 1, DPAD = 2 };
    enum Shape { ROUND = 0, PILL = 1 };
    constexpr int NONE = -1, CAMERA = -2, IGNORED = -3;
    constexpr int SLOTS = 16;
    constexpr float LOOK_COUNTS_PER_POINT = 3.0f; // Android: 3 counts per dp; a point is about a dp

    struct Ctl
    {
        int kind, bits, shape;
        float cx, cy, r;
        const char *label;
    };

    struct Slot
    {
        void *touch = nullptr; // the UITouch (identity only)
        int target = NONE;     // a control's index, CAMERA, IGNORED, or NONE for a free slot
        int bits = 0;
        float x = 0, y = 0;
    };

    // [ios] the layout editor: a control's name in the saved layout (the four face buttons are one group, "FACE")
    std::string keyOf(const Ctl &c)
    {
        if (c.kind == STICK)
            return "LSTICK";
        if (c.kind == DPAD)
            return "DPAD";
        if ((c.bits & (TRIANGLE | CIRCLE | CROSS | SQUARE)) != 0)
            return "FACE";
        return c.label;
    }

    struct Xf // the player's move (points, from the default place) and size factor of one group
    {
        float dx = 0, dy = 0, s = 1;
    };
    struct Info // where the layout put a group: the default centre and the centre now
    {
        float defx = 0, defy = 0, curx = 0, cury = 0;
    };
    constexpr float XF_MIN = 0.5f, XF_MAX = 2.0f;

    // ---- the settings (NSUserDefaults) ----
    NSString *const kMode = @"vcs.touch.mode", *const kOpacity = @"vcs.touch.opacity", *const kScale = @"vcs.touch.scale",
             *const kHaptics = @"vcs.touch.haptics", *const kShown = @"vcs.touch.shown";

    float clampf(float v, float lo, float hi) { return std::max(lo, std::min(hi, v)); }

    // the palette (android Palette.java): VCS's dusk, LCS's amber and steel blue on navy
    struct Palette
    {
        uint32_t glass, teal, pink, ink;
    };
    Palette palette()
    {
        const char *game = std::getenv("VCS_IOS_PLAYING"); // set by ios_main.mm once the game is chosen (one app, two games)
        const bool lcs = game && std::strcmp(game, "lcs") == 0;
        static const Palette vcs = {0x1A1430, 0x3FE0CF, 0xFF5AAE, 0xF4F0FF};
        static const Palette lcsP = {0x0F0F22, 0x74AEDA, 0xF9B035, 0xF4F4F8};
        return lcs ? lcsP : vcs;
    }

    // a 0 / 1 key of Documents/vcs.ini (pad.pedals), read at each layout as Android's VcsIni does
    bool iniFlag(const char *key, bool def)
    {
        FILE *f = std::fopen((vcs_ios::documentsDir() + "/vcs.ini").c_str(), "r");
        if (!f)
            return def;
        bool value = def;
        char line[256];
        const size_t keyLen = std::strlen(key);
        while (std::fgets(line, sizeof(line), f))
        {
            const char *p = line;
            while (*p == ' ' || *p == '\t')
                ++p;
            if (std::strncmp(p, key, keyLen) != 0)
                continue;
            p += keyLen;
            while (*p == ' ' || *p == '\t')
                ++p;
            if (*p != '=')
                continue;
            value = std::atoi(p + 1) != 0;
        }
        std::fclose(f);
        return value;
    }
}

namespace vcs_ios
{
    TouchMode touchMode()
    {
        if (const char *env = std::getenv("VCS_IOS_TOUCH"); env && *env) // Documents/env.txt: the test switch wins
        {
            if (!strcasecmp(env, "on"))
                return TouchMode::On;
            if (!strcasecmp(env, "off"))
                return TouchMode::Off;
            if (!strcasecmp(env, "auto"))
                return TouchMode::Auto;
        }
        NSInteger m = [NSUserDefaults.standardUserDefaults integerForKey:kMode];
        return m == 1 ? TouchMode::On : m == 2 ? TouchMode::Off : TouchMode::Auto;
    }
    void setTouchMode(TouchMode mode) { [NSUserDefaults.standardUserDefaults setInteger:static_cast<NSInteger>(mode) forKey:kMode]; }

    float touchOpacity()
    {
        id v = [NSUserDefaults.standardUserDefaults objectForKey:kOpacity];
        return v ? clampf([v floatValue], 0.2f, 1.0f) : 0.6f;
    }
    void setTouchOpacity(float opacity) { [NSUserDefaults.standardUserDefaults setFloat:clampf(opacity, 0.2f, 1.0f) forKey:kOpacity]; }

    float touchScale()
    {
        id v = [NSUserDefaults.standardUserDefaults objectForKey:kScale];
        return v ? clampf([v floatValue], 0.6f, 1.6f) : 1.0f;
    }
    void setTouchScale(float scale) { [NSUserDefaults.standardUserDefaults setFloat:clampf(scale, 0.6f, 1.6f) forKey:kScale]; }

    bool touchHaptics()
    {
        id v = [NSUserDefaults.standardUserDefaults objectForKey:kHaptics];
        return v ? [v boolValue] : true;
    }
    void setTouchHaptics(bool on) { [NSUserDefaults.standardUserDefaults setBool:on forKey:kHaptics]; }
}

@interface VcsTouchView : UIView
- (void)tick;
@end

@implementation VcsTouchView
{
    std::vector<Ctl> _c;
    Slot _slots[SLOTS];
    int _stickIdx, _cruiseIdx, _crossIdx, _aimIdx;
    int _pressed[32];
    int _sentButtons;
    float _sentLx, _sentLy;
    bool _sentOn;
    // the left stick: its centre follows the thumb (floating); x, y -1..1, down / right +
    int _stickSlot;
    float _stickCx, _stickCy, _stickX, _stickY;
    // the top buttons: 0 show / hide (long press: settings), 1 settings menu, 2 layout editor (a gamepad), 3 trainer
    float _tr, _topX[4], _topY;
    void *_topTouch[4];
    bool _topLong;
    // state
    int _gameState;
    bool _gamepad, _shown, _haptics, _portrait, _vehicle, _trigPedals;
    bool _cruiseOn, _aimOn;
    vcs_ios::TouchMode _mode;
    float _opacity, _scale, _drawOp;
    float _frameBottom;
    UIImpactFeedbackGenerator *_haptic;
    CADisplayLink *_link;
    CGSize _laidOut;
    UIEdgeInsets _laidInsets;
    // the layout editor (docs/IOS.md "Layout editor"): the saved moves / sizes by group name, per screen (_prof)
    std::map<std::string, Xf> _xf;
    std::map<std::string, Info> _info;
    std::string _prof, _selKey;
    bool _editing, _resetArmed, _dragging, _dragMoved;
    void *_editTouch;
    CGPoint _grab, _dragStart;
    float _pinchBase;
    int _barPos;
    double _hintUntil;
    UIView *_bar;
    UILabel *_barLabel;
    UISlider *_barSlider;
    UIButton *_barResetAll;
    UIPinchGestureRecognizer *_pinch;
}

- (instancetype)initWithFrame:(CGRect)frame
{
    if ((self = [super initWithFrame:frame]))
    {
        _stickIdx = _cruiseIdx = _crossIdx = _aimIdx = -1;
        self.backgroundColor = UIColor.clearColor;
        self.opaque = NO;
        self.multipleTouchEnabled = YES;
        self.userInteractionEnabled = YES;
        self.contentMode = UIViewContentModeRedraw;
        self.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
        self.contentScaleFactor = std::min<CGFloat>(UIScreen.mainScreen.scale, 2.0); // a full-window backing store: keep it modest
        _haptic = [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleLight];
        for (int k = 0; k < 4; ++k)
            _topTouch[k] = nullptr;
        _stickSlot = -1;
        _editTouch = nullptr;
        _hintUntil = CACurrentMediaTime() + 12; // the first seconds: a caption under the top-left button says it opens settings
        _pinch = [[UIPinchGestureRecognizer alloc] initWithTarget:self action:@selector(pinched:)];
        _pinch.cancelsTouchesInView = NO;
        _pinch.delaysTouchesBegan = NO;
        _pinch.enabled = NO; // only while the layout is edited
        [self addGestureRecognizer:_pinch];
        _frameBottom = 0;
        _sentButtons = -1;
        _sentLx = _sentLy = 2;
        std::memset(_pressed, 0, sizeof(_pressed));
        id shown = [NSUserDefaults.standardUserDefaults objectForKey:kShown];
        _shown = shown ? [shown boolValue] : true;
        [self loadSettings];
        _link = [CADisplayLink displayLinkWithTarget:self selector:@selector(tick)];
        _link.preferredFramesPerSecond = 30;
        [_link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
    }
    return self;
}

- (void)loadSettings
{
    _mode = vcs_ios::touchMode();
    _opacity = vcs_ios::touchOpacity();
    _scale = vcs_ios::touchScale();
    _haptics = vcs_ios::touchHaptics();
}

// ---- state ----

- (bool)visible { return _editing || _mode == vcs_ios::TouchMode::On || (_mode == vcs_ios::TouchMode::Auto && !_gamepad); }
- (bool)active { return !_editing && [self visible] && _shown; } // editing: no input to the game
- (bool)menuOpen { return (_gameState & (vcs_android::STATE_SETTINGS_MENU | vcs_android::STATE_TRAINER)) != 0; }
- (bool)inVehicle { return (_gameState & STATE_IN_VEHICLE) != 0; }
- (bool)menuHides:(int)i
{
    return !_editing && [self menuOpen] && _c[i].kind != DPAD && (_c[i].bits & (TRIANGLE | CIRCLE | CROSS | SQUARE)) == 0;
}

- (void)releaseAll
{
    for (Slot &s : _slots)
        s = Slot{};
    _stickSlot = -1;
    _stickX = _stickY = 0;
    for (int k = 0; k < 4; ++k)
        _topTouch[k] = nullptr;
    if (_stickIdx >= 0 && _stickIdx < static_cast<int>(_c.size())) // not before the first layout (ivars start at 0)
    {
        _stickCx = _c[_stickIdx].cx;
        _stickCy = _c[_stickIdx].cy;
    }
    [self send];
    [self setNeedsDisplay];
}

// every 1/30 s on the main thread: the game's state, a controller coming or going, the settings, the window
- (void)tick
{
    UIView *host = self.superview;
    if (!host)
        return;
    const bool pad = vcs_android::realGamepadConnected();
    const int gs = vcs_android::gameState();
    const bool wasVisible = [self visible];
    const vcs_ios::TouchMode mode = vcs_ios::touchMode();
    const float opacity = vcs_ios::touchOpacity(), scale = vcs_ios::touchScale();
    const bool relayout = scale != _scale;
    const bool redraw = opacity != _opacity;
    _mode = mode;
    _opacity = opacity;
    _scale = scale;
    _haptics = vcs_ios::touchHaptics();
    if (pad != _gamepad)
    {
        _gamepad = pad;
        std::fprintf(stderr, "[touch] %s: on-screen controls %s\n", pad ? "a gamepad is connected" : "no gamepad",
                     [self active] ? "shown" : "hidden");
    }
    if ([self visible] != wasVisible)
    {
        [self releaseAll];
        self.hidden = ![self visible];
    }
    else
        self.hidden = ![self visible];
    const int was = _gameState;
    _gameState = gs;
    if (((was ^ gs) & (vcs_android::STATE_SETTINGS_MENU | vcs_android::STATE_TRAINER)) != 0)
        [self releaseAll]; // a menu opens or closes: nothing stays held
    const bool carNow = (gs & STATE_IN_VEHICLE) != 0, carWas = (was & STATE_IN_VEHICLE) != 0;
    if (carNow != carWas)
    {
        _cruiseOn = _aimOn = false; // the lock and free aim end with the vehicle (Android's setGameState)
        std::fprintf(stderr, "[touch] %s\n", carNow ? "in a vehicle" : "on foot");
    }
    if (carNow != _vehicle || relayout)
    {
        [self releaseAll];
        [self layout];
    }
    if ((_cruiseOn || _aimOn) && !vcs_android::lookWanted()) // a menu or a cutscene: nothing stays latched
    {
        _cruiseOn = _aimOn = false;
        [self send];
    }
    if (_hintUntil > 0 && CACurrentMediaTime() > _hintUntil)
    {
        _hintUntil = 0;
        [self setNeedsDisplay];
    }
    if (redraw || gs != was)
        [self setNeedsDisplay];
}

- (void)layoutSubviews
{
    [super layoutSubviews];
    const CGSize size = self.bounds.size;
    const UIEdgeInsets si = self.safeAreaInsets;
    if (size.width != _laidOut.width || size.height != _laidOut.height || si.left != _laidInsets.left ||
        si.right != _laidInsets.right || si.top != _laidInsets.top || si.bottom != _laidInsets.bottom)
    {
        [self releaseAll];
        [self layout];
        [self layoutBar];
    }
}

// ---- the layout (TouchControls.java layoutLandscape / layoutPortrait; the points are the unit) ----

- (int)add:(int)kind bits:(int)bits shape:(int)shape x:(float)x y:(float)y r:(float)r label:(const char *)label
{
    if (_c.size() >= 24)
        return -1;
    _c.push_back({kind, bits, shape, x, y, r, label});
    return static_cast<int>(_c.size()) - 1;
}

- (void)addFace:(float)fx y:(float)fy rFace:(float)rFace off:(float)off rSmall:(float)rSmall
{
    _cruiseIdx = -1;
    [self add:BUTTON bits:TRIANGLE shape:ROUND x:fx y:fy - off r:rFace label:""];
    [self add:BUTTON bits:CIRCLE shape:ROUND x:fx + off y:fy r:rFace label:""];
    _crossIdx = [self add:BUTTON bits:CROSS shape:ROUND x:fx y:fy + off r:rFace label:""];
    [self add:BUTTON bits:SQUARE shape:ROUND x:fx - off y:fy r:rFace label:""];
    if (_vehicle || _editing) // the accelerator lock (Android's "Controls extras", on by default)
        _cruiseIdx = [self add:BUTTON bits:0 shape:ROUND x:fx y:fy + off * 2.1f r:rSmall label:"LOCK"];
}

- (void)layout
{
    const CGSize size = self.bounds.size;
    const float w = size.width, h = size.height;
    if (w <= 0 || h <= 0)
        return;
    _laidOut = size;
    _laidInsets = self.safeAreaInsets;
    _vehicle = [self inVehicle];
    if (!_editing)
        _trigPedals = iniFlag("pad.pedals", true); // read at each layout, as on Android (not on each step of an edit)
    _c.clear();
    _stickIdx = _cruiseIdx = _crossIdx = _aimIdx = -1;
    const float L = _laidInsets.left, R = w - _laidInsets.right, T = _laidInsets.top, B = h - _laidInsets.bottom;
    _portrait = h > w * 1.05f;
    float d;
    const float m = 14;
    if (!_portrait)
    {
        // a phone's height is the Android phone's; an iPad's is larger, so the controls grow a little and the shoulders stay in
        // the top corners (Android's tablets keep the bottom 380 units)
        const float fit = h < 340 ? h / 340 : std::min(1.3f, 1 + (h - 340) / 1500);
        d = _scale * fit;
        const bool tall = h > 480;
        const float y0 = tall ? T : std::max(T, h - 380 * d), bh = B - y0;
        const float bar = std::max(0.0f, (w - h * 4.0f / 3.0f) / 2); // each black bar beside the 4:3 picture
        const float rStick = 60 * d, rPad = 48 * d, rFace = 26 * d, rSh = 25 * d, rSmall = 17 * d, off = 1.65f * rFace;
        const float shY = y0 + m + 0.7f * rSh;
        [self add:BUTTON bits:L2 shape:PILL x:L + m + rSh y:shY r:rSh label:"L2"];
        [self add:BUTTON bits:L1 shape:PILL x:L + m + 3 * rSh + 10 * d y:shY r:rSh label:"L1"];
        [self add:BUTTON bits:R2 shape:PILL x:R - m - rSh y:shY r:rSh label:"R2"];
        [self add:BUTTON bits:R1 shape:PILL x:R - m - 3 * rSh - 10 * d y:shY r:rSh label:"R1"];
        [self add:BUTTON bits:SELECT shape:PILL x:L + m + 4 * rSh + 24 * d + rSmall * 1.3f y:shY r:rSmall * 1.3f label:"SELECT"];
        [self add:BUTTON bits:START shape:PILL x:R - m - 4 * rSh - 24 * d - rSmall * 1.3f y:shY r:rSmall * 1.3f label:"START"];
        const float top = shY + rSh + 10 * d;
        const float lx = std::max(L + m + rStick, bar / 2);
        float ly = tall ? B - m - 2 * rPad - rStick - 10 * d : std::max(y0 + bh * 0.45f, top + rStick);
        ly = std::max(ly, top + rStick);
        _stickIdx = [self add:STICK bits:0 shape:ROUND x:lx y:ly r:rStick label:""];
        [self add:DPAD bits:UP | DOWN | LEFT | RIGHT shape:ROUND x:std::max(L + m + rPad, bar / 2) y:B - m - rPad r:rPad label:""];
        const float fx = std::min(R - m - rFace - off, w - bar / 2), fy = ly;
        [self addFace:fx y:fy rFace:rFace off:off rSmall:rSmall];
        if (!_vehicle || _editing)
            _aimIdx = [self add:BUTTON bits:0 shape:ROUND x:std::min(R - m - rSmall, fx + off) - 2.8f * rSmall y:B - m - rSmall
                              r:rSmall * 1.15f label:"AIM"];
    }
    else
    {
        // an upright screen: the picture (4:3) at the top, the controls in the space below it, as a handheld
        _frameBottom = std::min(h, w * 0.75f + T * 0.0f);
        const float top = _frameBottom, bh = B - top;
        const float fit = std::min(1.0f, std::min(bh / 290.0f, w / 340.0f));
        d = _scale * fit;
        const float pm = 12 * std::min(1.0f, fit + 0.2f);
        const float rStick = 52 * d, rPad = 46 * d, rFace = 25 * d, rSh = 24 * d, rSmall = 16 * d, off = 1.65f * rFace;
        const float shY = top + pm + 0.85f * rSh, rSel = rSmall * 1.3f;
        [self add:BUTTON bits:L2 shape:PILL x:L + pm + rSh y:shY r:rSh label:"L2"];
        [self add:BUTTON bits:L1 shape:PILL x:L + pm + 3 * rSh + 10 * d y:shY r:rSh label:"L1"];
        [self add:BUTTON bits:R2 shape:PILL x:R - pm - rSh y:shY r:rSh label:"R2"];
        [self add:BUTTON bits:R1 shape:PILL x:R - pm - 3 * rSh - 10 * d y:shY r:rSh label:"R1"];
        [self add:BUTTON bits:SELECT shape:PILL x:w / 2 - rSel - 4 * d y:shY r:rSel label:"SELECT"];
        [self add:BUTTON bits:START shape:PILL x:w / 2 + rSel + 4 * d y:shY r:rSel label:"START"];
        const float row = shY + 0.85f * rSh + 8 * d;
        const float px = L + pm + rPad + 4 * d, sx = px + rPad * 1.1f, sy = B - pm - rStick;
        _stickIdx = [self add:STICK bits:0 shape:ROUND x:sx y:sy r:rStick label:""];
        [self add:DPAD bits:UP | DOWN | LEFT | RIGHT shape:ROUND x:px y:row + rPad r:rPad label:""];
        const float fx = R - pm - rFace - off, fy = row + off + rFace;
        [self addFace:fx y:fy rFace:rFace off:off rSmall:rSmall];
        if (!_vehicle || _editing)
            _aimIdx = [self add:BUTTON bits:0 shape:ROUND x:R - pm - rSmall - 2.8f * rSmall y:B - pm - rSmall r:rSmall * 1.15f
                              label:"AIM"];
    }
    // push apart what still overlaps (a large size on a small screen): the later control moves towards the middle
    const float dd = d;
    for (int pass = 0; pass < 4; ++pass)
        for (size_t j = 0; j < _c.size(); ++j)
            for (size_t i = 0; i < j; ++i)
            {
                const float dx = _c[j].cx - _c[i].cx, dy = _c[j].cy - _c[i].cy, need = _c[i].r + _c[j].r + 2 * dd;
                if (dx * dx + dy * dy >= need * need)
                    continue;
                const float move = std::sqrt(std::max(0.0f, need * need - dy * dy)) - std::fabs(dx);
                _c[j].cx += _c[j].cx < w / 2 ? move : -move;
            }
    {
        // the player's layout of this screen (orientation and size in points): each group moved and scaled
        char key[48];
        std::snprintf(key, sizeof(key), "%c.%dx%d", _portrait ? 'P' : 'L', static_cast<int>(std::lround(w)), static_cast<int>(std::lround(h)));
        if (_prof != key)
        {
            _prof = key;
            [self loadXf];
        }
        [self applyXf:L top:T right:R bottom:B];
    }
    // the top buttons, centred: show / hide, the game's settings menu, the trainer
    _tr = 10;
    const float step = 4.9f * _tr;
    _topY = T + m + _tr;
    for (int k = 0; k < 4; ++k)
        _topX[k] = w / 2 + (k - 1.5f) * step;
    if (_stickSlot < 0 && _stickIdx >= 0)
    {
        _stickCx = _c[_stickIdx].cx;
        _stickCy = _c[_stickIdx].cy;
    }
    if (!_editing)
        std::fprintf(stderr, "[touch] screen %.0fx%.0f (safe %.0f %.0f %.0f %.0f): %s layout%s, pedals %s\n", w, h, _laidInsets.top,
                 _laidInsets.left, _laidInsets.bottom, _laidInsets.right, _portrait ? "portrait" : "landscape",
                 _vehicle ? " (vehicle)" : "", _trigPedals ? "on" : "off");
    [self send];
    [self setNeedsDisplay];
}

// ---- hit testing and touches ----

- (int)topAt:(CGPoint)p
{
    if (![self visible] || _editing)
        return -1;
    const float g = _tr * 2.4f; // a 48 point target around a small drawing
    for (int k = 0; k < 4; ++k)
    {
        const float dx = p.x - _topX[k], dy = p.y - _topY;
        if (dx * dx + dy * dy <= g * g)
            return k;
    }
    return -1;
}

- (int)hit:(CGPoint)p
{
    int best = -1;
    float bestD = FLT_MAX;
    for (int i = 0; i < static_cast<int>(_c.size()); ++i)
    {
        if ([self menuHides:i])
            continue;
        const Ctl &c = _c[i];
        const float dx = p.x - c.cx, dy = p.y - c.cy;
        float q;
        if (c.kind == BUTTON && c.shape == PILL)
        {
            if (std::fabs(dx) > c.r * 1.15f || std::fabs(dy) > c.r * 0.85f)
                continue;
            q = std::fabs(dx) / c.r;
        }
        else
        {
            const float slop = c.kind == BUTTON ? 1.2f : 1.15f;
            q = std::hypot(dx, dy) / c.r;
            if (q > slop)
                continue;
        }
        if (q < bestD)
        {
            bestD = q;
            best = i;
        }
    }
    return best;
}

- (int)hitButton:(CGPoint)p
{
    const int i = [self hit:p];
    return i >= 0 && _c[i].kind == BUTTON ? i : -1;
}

// SDL's view underneath gets what is not ours: a touch that lands in a menu is the mouse's click for Dear ImGui. The decision
// is made once, when the finger goes down; a finger we took stays ours until it lifts.
- (UIView *)hitTest:(CGPoint)point withEvent:(UIEvent *)event
{
    if (_editing && !self.hidden) // the editor: the toolbar's controls, else this view (it takes every touch)
        return [super hitTest:point withEvent:event] ?: self;
    if (![self visible] || self.hidden)
        return nil;
    if ([self topAt:point] >= 0)
        return self;
    if (![self active])
        return nil;
    if ([self hit:point] >= 0 || vcs_android::lookWanted())
        return self;
    return nil;
}

- (int)slotOf:(UITouch *)t
{
    for (int s = 0; s < SLOTS; ++s)
        if (_slots[s].target != NONE && _slots[s].touch == (__bridge void *)t)
            return s;
    return -1;
}

- (int)freeSlot
{
    for (int s = 0; s < SLOTS; ++s)
        if (_slots[s].target == NONE)
            return s;
    return -1;
}

- (void)track:(int)s x:(float)x y:(float)y
{
    Slot &sl = _slots[s];
    const int t = sl.target;
    if (t == CAMERA)
    {
        const float dx = (x - sl.x) * LOOK_COUNTS_PER_POINT, dy = (y - sl.y) * LOOK_COUNTS_PER_POINT;
        if (dx != 0 || dy != 0)
            vcs_android::addTouchLook(dx, dy);
    }
    else if (t >= 0 && _c[t].kind == BUTTON)
    {
        // a finger slides onto a neighbour (Square to Cross), lets go off them, and presses again when back on one
        const int b = [self hitButton:CGPointMake(x, y)];
        if (b >= 0)
            sl.target = b;
        sl.bits = b >= 0 ? _c[b].bits : 0;
    }
    else if (t >= 0 && _c[t].kind == DPAD)
    {
        const float dx = x - _c[t].cx, dy = y - _c[t].cy;
        if (std::hypot(dx, dy) < _c[t].r * 0.25f)
            sl.bits = 0;
        else
        {
            // eight ways (y grows downwards): 0 right, 2 down, 4 left, 6 up
            const int sector = (static_cast<int>(std::lround(std::atan2(dy, dx) / (M_PI / 4))) + 8) % 8;
            static const int dirs[8] = {RIGHT, RIGHT | DOWN, DOWN, DOWN | LEFT, LEFT, LEFT | UP, UP, UP | RIGHT};
            sl.bits = dirs[sector];
        }
    }
    else if (t >= 0 && _c[t].kind == STICK)
    {
        const float rr = _c[t].r;
        float dx = x - _stickCx, dy = y - _stickCy;
        const float len = std::hypot(dx, dy);
        if (len > rr) // the stick's centre follows a thumb that goes past its edge
        {
            _stickCx = x - dx / len * rr;
            _stickCy = y - dy / len * rr;
            dx = dx / len * rr;
            dy = dy / len * rr;
        }
        _stickX = dx / rr;
        _stickY = dy / rr;
    }
    sl.x = x;
    sl.y = y;
}

- (void)releaseSlot:(int)s
{
    if (s < 0)
        return;
    if (s == _stickSlot)
    {
        _stickSlot = -1;
        _stickX = _stickY = 0;
        if (_stickIdx >= 0)
        {
            _stickCx = _c[_stickIdx].cx;
            _stickCy = _c[_stickIdx].cy;
        }
    }
    _slots[s] = Slot{};
}

- (void)down:(UITouch *)touch at:(CGPoint)p
{
    const int s = [self freeSlot];
    if (s < 0)
        return;
    const bool look = vcs_android::lookWanted(); // playing, no menu open: every touch is the controls' or the camera's
    int t = [self hit:p];
    const bool onStick = t >= 0 && _c[t].kind == STICK;
    if (onStick && _stickSlot >= 0)
        t = IGNORED;
    if (t == NONE)
    {
        if (!look)
            t = IGNORED;
        else if (p.x >= self.bounds.size.width / 2 || (_portrait && p.y < _frameBottom))
            t = CAMERA; // the free right half (upright: the whole picture): the drag is the mouse camera
        else if (_stickSlot < 0 && _stickIdx >= 0)
        {
            t = _stickIdx; // the free left half: the stick, centred under the thumb
            _stickCx = p.x;
            _stickCy = p.y;
        }
        else
            t = IGNORED;
    }
    else if (onStick && t != IGNORED)
    {
        _stickCx = _c[t].cx;
        _stickCy = _c[t].cy;
    }
    if (t >= 0 && t == _cruiseIdx)
    {
        _cruiseOn = !_cruiseOn && look; // the accelerator lock: Cross held until Brake or a second tap
        std::fprintf(stderr, "[touch] accelerator lock %s\n", _cruiseOn ? "on" : "off");
    }
    if (t >= 0 && t == _aimIdx)
    {
        _aimOn = !_aimOn && look; // free aim: R1 + L3 held until a second tap, a vehicle or a menu
        std::fprintf(stderr, "[touch] free aim %s\n", _aimOn ? "on" : "off");
    }
    Slot &sl = _slots[s];
    sl.touch = (__bridge void *)touch;
    sl.target = t;
    sl.bits = t >= 0 && _c[t].kind == BUTTON ? _c[t].bits : 0;
    sl.x = p.x;
    sl.y = p.y;
    if (t >= 0 && _c[t].kind == STICK)
        _stickSlot = s;
    if (t >= 0 && _c[t].kind != BUTTON)
        [self track:s x:p.x y:p.y];
}

- (void)touchesBegan:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
    if (_editing)
    {
        [self editBegan:touches];
        return;
    }
    [_haptic prepare];
    for (UITouch *touch in touches)
    {
        const CGPoint p = [touch locationInView:self];
        const int k = [self topAt:p];
        if (k >= 0 && !_topTouch[k])
        {
            _topTouch[k] = (__bridge void *)touch;
            if (k == 0)
            {
                _topLong = false;
                [self performSelector:@selector(longPress) withObject:nil afterDelay:0.6];
            }
            if (_haptics)
                [_haptic impactOccurred];
            continue;
        }
        if ([self active])
            [self down:touch at:p];
    }
    [self send];
}

- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
    if (_editing)
    {
        [self editMoved:touches];
        return;
    }
    for (UITouch *touch in touches)
    {
        const int s = [self slotOf:touch];
        if (s >= 0)
        {
            const CGPoint p = [touch locationInView:self];
            [self track:s x:p.x y:p.y];
        }
    }
    [self send];
}

- (void)touchesEnded:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
    if (_editing)
    {
        [self editEnded:touches];
        return;
    }
    for (UITouch *touch in touches)
    {
        bool top = false;
        for (int k = 0; k < 4; ++k)
            if (_topTouch[k] == (__bridge void *)touch)
            {
                top = true;
                _topTouch[k] = nullptr;
                if (k == 0)
                    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(longPress) object:nil];
                if ([self topAt:[touch locationInView:self]] != k || (k == 0 && _topLong))
                    break;
                if (k == 0)
                {
                    _shown = !_shown;
                    [NSUserDefaults.standardUserDefaults setBool:_shown forKey:kShown];
                    std::fprintf(stderr, "[touch] on-screen controls %s by the player\n", _shown ? "shown" : "hidden");
                    [self releaseAll];
                }
                else if (k == 1)
                {
                    std::fprintf(stderr, "[touch] settings button: the settings menu opens / closes\n");
                    vcs_android::requestMenuToggle();
                }
                else if (k == 2)
                {
                    std::fprintf(stderr, "[touch] layout button: the layout editor opens\n");
                    [self beginEdit];
                }
                else
                {
                    std::fprintf(stderr, "[touch] trainer button: the trainer opens / closes\n");
                    vcs_android::requestTrainerToggle();
                }
            }
        if (!top)
            [self releaseSlot:[self slotOf:touch]];
    }
    [self send];
    [self setNeedsDisplay];
}

- (void)touchesCancelled:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
    if (_editing)
    {
        [self editEnded:touches];
        return;
    }
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(longPress) object:nil];
    [self releaseAll];
}

// ---- the pad ----

// The pad as the fingers hold it, to the shared native state when it changed; a tick for each new press
- (void)send
{
    int b = 0;
    int now[32] = {};
    const int n = static_cast<int>(_c.size());
    for (const Slot &s : _slots)
    {
        const int t = s.target;
        if (t < 0 || t >= n)
            continue;
        b |= s.bits;
        now[t] |= _c[t].kind == STICK || t == _cruiseIdx || t == _aimIdx ? 1 : s.bits; // what each control shows held
    }
    const bool on = [self active];
    if (!on)
    {
        b = 0;
        std::memset(now, 0, sizeof(now));
    }
    if (_cruiseOn && (!on || (b & SQUARE) != 0 || !_vehicle))
        _cruiseOn = false;
    if (_cruiseOn)
        b |= CROSS;
    if (_aimOn && (!on || _vehicle || [self inVehicle]))
        _aimOn = false;
    if (_aimOn)
        b |= R1 | L3;
    if (on && _aimIdx >= 0 && _aimOn)
        now[_aimIdx] |= 1;
    if (on && _crossIdx >= 0 && (b & CROSS) != 0)
        now[_crossIdx] |= CROSS;
    if (on && _cruiseIdx >= 0 && _cruiseOn)
        now[_cruiseIdx] |= 1;
    bool tick = false, changed = false;
    for (int i = 0; i < n; ++i)
    {
        if (_c[i].kind == BUTTON ? (now[i] & ~_pressed[i]) != 0 : _c[i].kind == DPAD && _pressed[i] == 0 && now[i] != 0)
            tick = true;
        if (now[i] != _pressed[i])
            changed = true;
        _pressed[i] = now[i];
    }
    if (on && _trigPedals && [self inVehicle] && ![self menuOpen] && (_gameState & vcs_android::STATE_PAUSE_MENU) == 0)
    {
        // Triggers as pedals: the game has its gamepad driving layout, the on-screen buttons keep the PS2's meanings
        // (issue 30; Android's TouchDriving.java has the same table); menus keep the plain pad
        const int in = b;
        b &= ~(CROSS | SQUARE | L1 | R1 | L2 | R2);
        const int table[][2] = {{CROSS, R2}, {SQUARE, L2}, {L1, SQUARE}, {R1, CROSS}, {L2, L1}, {R2, R1}};
        for (const auto &t : table)
            if ((in & t[0]) != 0)
                b |= t[1];
    }
    const float lx = on ? _stickX : 0, ly = on ? _stickY : 0;
    if (b != _sentButtons || lx != _sentLx || ly != _sentLy || on != _sentOn)
    {
        const float axes[platform::AXIS_COUNT] = {lx, ly, 0, 0, (b & L2) != 0 ? 1.0f : 0.0f, (b & R2) != 0 ? 1.0f : 0.0f};
        vcs_android::setTouchPad(on, static_cast<uint32_t>(b & PAD_BUTTONS), axes);
        _sentButtons = b;
        _sentLx = lx;
        _sentLy = ly;
        _sentOn = on;
        changed = true;
    }
    if (tick && _haptics)
        [_haptic impactOccurred];
    if (changed)
        [self setNeedsDisplay];
}

// ---- the settings: a long press on the show / hide button ----

- (void)longPress
{
    _topLong = true;
    _topTouch[0] = nullptr;
    [self presentSettings];
}

- (void)presentSettings
{
    UIViewController *vc = self.window.rootViewController;
    while (vc.presentedViewController)
        vc = vc.presentedViewController;
    if (!vc)
        return;
    UIAlertController *a = [UIAlertController alertControllerWithTitle:@"On-screen controls"
                                                               message:@"Tap a row to change it."
                                                        preferredStyle:UIAlertControllerStyleAlert];
    __weak VcsTouchView *me = self;
    static const char *const kModeNames[] = {"Auto (shown without a controller)", "On", "Off"};
    const int mode = static_cast<int>(vcs_ios::touchMode());
    [a addAction:[UIAlertAction actionWithTitle:[NSString stringWithFormat:@"Show: %s", kModeNames[mode]]
                                          style:UIAlertActionStyleDefault
                                        handler:^(UIAlertAction *) {
                                            vcs_ios::setTouchMode(static_cast<vcs_ios::TouchMode>((mode + 1) % 3));
                                            [me presentSettings];
                                        }]];
    const int op = static_cast<int>(std::lround(vcs_ios::touchOpacity() * 100));
    [a addAction:[UIAlertAction actionWithTitle:[NSString stringWithFormat:@"Opacity: %d%%", op]
                                          style:UIAlertActionStyleDefault
                                        handler:^(UIAlertAction *) {
                                            vcs_ios::setTouchOpacity(op >= 100 ? 0.3f : vcs_ios::touchOpacity() + 0.1f);
                                            [me presentSettings];
                                        }]];
    const int sz = static_cast<int>(std::lround(vcs_ios::touchScale() * 100));
    [a addAction:[UIAlertAction actionWithTitle:[NSString stringWithFormat:@"Size: %d%%", sz]
                                          style:UIAlertActionStyleDefault
                                        handler:^(UIAlertAction *) {
                                            vcs_ios::setTouchScale(sz >= 150 ? 0.7f : vcs_ios::touchScale() + 0.1f);
                                            [me presentSettings];
                                        }]];
    const bool hp = vcs_ios::touchHaptics();
    [a addAction:[UIAlertAction actionWithTitle:[NSString stringWithFormat:@"Vibrate on press: %@", hp ? @"On" : @"Off"]
                                          style:UIAlertActionStyleDefault
                                        handler:^(UIAlertAction *) {
                                            vcs_ios::setTouchHaptics(!hp);
                                            [me presentSettings];
                                        }]];
    [a addAction:[UIAlertAction actionWithTitle:@"Edit layout (move / resize the controls)"
                                          style:UIAlertActionStyleDefault
                                        handler:^(UIAlertAction *) { [me beginEdit]; }]];
    [a addAction:[UIAlertAction actionWithTitle:@"Close" style:UIAlertActionStyleCancel handler:nil]];
    [vc presentViewController:a animated:YES completion:nil];
}

// ---- drawing: a PS2 pad drawn here (no console or game artwork) ----

- (UIColor *)col:(float)a rgb:(uint32_t)rgb
{
    const float k = std::max(0.0f, std::min(1.0f, a * std::min(1.0f, _opacity * _drawOp)));
    return [UIColor colorWithRed:(rgb >> 16 & 0xFF) / 255.0 green:(rgb >> 8 & 0xFF) / 255.0 blue:(rgb & 0xFF) / 255.0 alpha:k];
}

- (uint32_t)accent:(const Ctl &)c { return c.cx < self.bounds.size.width / 2 ? palette().teal : palette().pink; }

- (void)text:(NSString *)s at:(CGPoint)p size:(float)size color:(UIColor *)color
{
    NSDictionary *attrs = @{NSFontAttributeName : [UIFont systemFontOfSize:size weight:UIFontWeightBold],
                            NSForegroundColorAttributeName : color};
    const CGSize sz = [s sizeWithAttributes:attrs];
    [s drawAtPoint:CGPointMake(p.x - sz.width / 2, p.y - sz.height / 2) withAttributes:attrs];
}

- (void)fillCircle:(CGPoint)p r:(float)r color:(UIColor *)color
{
    [color setFill];
    [[UIBezierPath bezierPathWithOvalInRect:CGRectMake(p.x - r, p.y - r, 2 * r, 2 * r)] fill];
}

- (void)strokePath:(UIBezierPath *)path color:(UIColor *)color width:(float)width
{
    path.lineWidth = width;
    path.lineCapStyle = kCGLineCapRound;
    path.lineJoinStyle = kCGLineJoinRound;
    [color setStroke];
    [path stroke];
}

- (void)line:(CGPoint)a to:(CGPoint)b color:(UIColor *)color width:(float)width
{
    UIBezierPath *p = [UIBezierPath bezierPath];
    [p moveToPoint:a];
    [p addLineToPoint:b];
    [self strokePath:p color:color width:width];
}

- (void)drawRect:(CGRect)rect
{
    if (![self visible])
        return;
    const Palette pal = palette();
    const float lw = 1.6f;
    _drawOp = 1;
    // the top buttons: faint pills over the game; the show / hide one stays when the controls are hidden
    if (!_editing)
    {
    const float ta = _shown ? 1.0f : 0.75f, hw = _tr * 1.3f, hh = _tr * 0.85f;
    for (int k = 0; k < 4; ++k)
    {
        const CGRect r = CGRectMake(_topX[k] - hw, _topY - hh, 2 * hw, 2 * hh);
        UIBezierPath *p = [UIBezierPath bezierPathWithRoundedRect:r cornerRadius:hh];
        [[UIColor colorWithRed:0x1A / 255.0 green:0x14 / 255.0 blue:0x30 / 255.0 alpha:0.4 * ta] setFill];
        [p fill];
        [self strokePath:p color:[UIColor colorWithRed:0xF4 / 255.0 green:0xF0 / 255.0 blue:1 alpha:0.45 * ta] width:lw];
    }
    for (int d = -1; d <= 1; ++d)
        [self fillCircle:CGPointMake(_topX[0] + d * _tr * 0.55f, _topY) r:_tr * 0.17f
                   color:[self colTop:0.8f * ta rgb:pal.teal]];
    if (!_shown)
        [self line:CGPointMake(_topX[0] - hw * 0.7f, _topY + hh * 0.6f) to:CGPointMake(_topX[0] + hw * 0.7f, _topY - hh * 0.6f)
             color:[self colTop:0.8f * ta rgb:pal.ink] width:lw];
    // the gear: a ring, eight teeth, a hub
    UIColor *gearColor = [self colTop:0.85f * ta rgb:pal.pink];
    UIBezierPath *ring = [UIBezierPath bezierPathWithOvalInRect:CGRectMake(_topX[1] - _tr * 0.38f, _topY - _tr * 0.38f, _tr * 0.76f, _tr * 0.76f)];
    [self strokePath:ring color:gearColor width:lw];
    for (int t = 0; t < 8; ++t)
    {
        const float a = t * M_PI / 4, ca = std::cos(a), sa = std::sin(a);
        [self line:CGPointMake(_topX[1] + ca * _tr * 0.42f, _topY + sa * _tr * 0.42f)
                to:CGPointMake(_topX[1] + ca * _tr * 0.62f, _topY + sa * _tr * 0.62f) color:gearColor width:lw];
    }
    [self fillCircle:CGPointMake(_topX[1], _topY) r:_tr * 0.12f color:gearColor];
    // the layout editor: a small gamepad (body, d-pad cross, two dots)
    {
        const float cx = _topX[2], cy = _topY, gw = _tr * 0.62f, gh = _tr * 0.38f;
        UIColor *gc = [self colTop:0.85f * ta rgb:pal.teal];
        UIBezierPath *body = [UIBezierPath bezierPathWithRoundedRect:CGRectMake(cx - gw, cy - gh, 2 * gw, 2 * gh) cornerRadius:gh * 0.9f];
        [self strokePath:body color:gc width:lw];
        [self line:CGPointMake(cx - gw * 0.55f, cy) to:CGPointMake(cx - gw * 0.15f, cy) color:gc width:lw];
        [self line:CGPointMake(cx - gw * 0.35f, cy - gh * 0.4f) to:CGPointMake(cx - gw * 0.35f, cy + gh * 0.4f) color:gc width:lw];
        [self fillCircle:CGPointMake(cx + gw * 0.3f, cy - gh * 0.12f) r:_tr * 0.08f color:gc];
        [self fillCircle:CGPointMake(cx + gw * 0.55f, cy + gh * 0.18f) r:_tr * 0.08f color:gc];
    }
    // the trainer: a four-point spark and a small twinkle
    UIBezierPath *spark = [UIBezierPath bezierPath];
    const float so = _tr * 0.56f, si = _tr * 0.14f, sx = _topX[3] - _tr * 0.12f, sy = _topY + _tr * 0.04f;
    for (int p = 0; p < 8; ++p)
    {
        const float a = -M_PI / 2 + p * M_PI / 4, rad = (p & 1) == 0 ? so : si;
        const CGPoint q = CGPointMake(sx + std::cos(a) * rad, sy + std::sin(a) * rad);
        p == 0 ? [spark moveToPoint:q] : [spark addLineToPoint:q];
    }
    [spark closePath];
    [[self colTop:0.85f * ta rgb:pal.teal] setFill];
    [spark fill];
    [self fillCircle:CGPointMake(_topX[3] + _tr * 0.5f, _topY - _tr * 0.4f) r:_tr * 0.11f color:[self colTop:0.8f * ta rgb:pal.ink]];

    }
    if (!_shown && !_editing)
        return;
    CGContextRef ctx = UIGraphicsGetCurrentContext();
    for (int i = 0; i < static_cast<int>(_c.size()); ++i)
    {
        if ([self menuHides:i])
            continue;
        const Ctl &c = _c[i];
        CGContextSaveGState(ctx);
        if (c.kind == STICK)
            [self drawStick:c];
        else if (c.kind == DPAD)
            [self drawDpad:c index:i];
        else if ((c.bits & (TRIANGLE | CIRCLE | CROSS | SQUARE)) != 0)
            [self drawFace:c index:i];
        else if (c.shape == PILL)
            [self drawTab:c index:i];
        else
            [self drawHex:c index:i];
        CGContextRestoreGState(ctx);
    }
    if (_editing)
        [self drawEditOutlines];
}

// the top buttons ignore the pad's opacity (they are a fixed faint pill)
- (UIColor *)colTop:(float)a rgb:(uint32_t)rgb
{
    return [UIColor colorWithRed:(rgb >> 16 & 0xFF) / 255.0 green:(rgb >> 8 & 0xFF) / 255.0 blue:(rgb & 0xFF) / 255.0 alpha:a];
}

// the PS2's colours for its face buttons' symbols
static uint32_t faceRgb(int b)
{
    switch (b)
    {
    case TRIANGLE: return 0x5ADCAA;
    case CIRCLE: return 0xFF696E;
    case CROSS: return 0x7DAAFF;
    case SQUARE: return 0xF096DC;
    default: return palette().ink;
    }
}

- (bool)doorIcon
{
    return (_gameState & vcs_android::STATE_NEAR_VEHICLE) != 0 &&
           (_gameState & (STATE_IN_VEHICLE | vcs_android::STATE_PAUSE_MENU | vcs_android::STATE_SETTINGS_MENU | vcs_android::STATE_TRAINER)) == 0;
}

// a diamond tile (a rounded square turned 45 degrees) with its symbol, lit in its colour and haloed while held
- (void)drawFace:(const Ctl &)c index:(int)i
{
    const bool held = _pressed[i] != 0;
    const float x = c.cx, y = c.cy, rr = c.r, s = rr * 0.78f, lw = 1.6f;
    const uint32_t rgb = faceRgb(c.bits), glass = palette().glass;
    if (held)
        [self fillCircle:CGPointMake(x, y) r:rr * 1.3f color:[self col:0.22f rgb:rgb]];
    CGContextRef ctx = UIGraphicsGetCurrentContext();
    CGContextTranslateCTM(ctx, x, y);
    CGContextRotateCTM(ctx, M_PI / 4);
    UIBezierPath *tile = [UIBezierPath bezierPathWithRoundedRect:CGRectMake(-s, -s, 2 * s, 2 * s) cornerRadius:s * 0.32f];
    [(held ? [self col:0.9f rgb:rgb] : [self col:0.5f rgb:glass]) setFill];
    [tile fill];
    [self strokePath:tile color:[self col:held ? 1.0f : 0.7f rgb:rgb] width:lw];
    CGContextRotateCTM(ctx, -M_PI / 4);
    CGContextTranslateCTM(ctx, -x, -y);
    const float g = rr * 0.36f, sw = std::max(lw, rr * 0.11f);
    UIColor *glyph = held ? [self col:1.0f rgb:glass] : [self col:1.0f rgb:rgb];
    switch (c.bits)
    {
    case TRIANGLE:
        if ([self doorIcon])
        {
            [self drawDoor:CGPointMake(x, y) g:g color:glyph width:sw];
            break;
        }
        {
            UIBezierPath *p = [UIBezierPath bezierPath];
            [p moveToPoint:CGPointMake(x, y - g)];
            [p addLineToPoint:CGPointMake(x + g * 0.95f, y + g * 0.7f)];
            [p addLineToPoint:CGPointMake(x - g * 0.95f, y + g * 0.7f)];
            [p closePath];
            [self strokePath:p color:glyph width:sw];
        }
        break;
    case CIRCLE:
        [self strokePath:[UIBezierPath bezierPathWithOvalInRect:CGRectMake(x - g * 0.85f, y - g * 0.85f, g * 1.7f, g * 1.7f)] color:glyph width:sw];
        break;
    case CROSS:
        [self line:CGPointMake(x - g * 0.8f, y - g * 0.8f) to:CGPointMake(x + g * 0.8f, y + g * 0.8f) color:glyph width:sw];
        [self line:CGPointMake(x - g * 0.8f, y + g * 0.8f) to:CGPointMake(x + g * 0.8f, y - g * 0.8f) color:glyph width:sw];
        break;
    default:
        [self strokePath:[UIBezierPath bezierPathWithRect:CGRectMake(x - g * 0.75f, y - g * 0.75f, g * 1.5f, g * 1.5f)] color:glyph width:sw];
        break;
    }
}

// a car door seen from the side (Triangle's glyph while an enterable vehicle is in reach), drawn here
- (void)drawDoor:(CGPoint)c g:(float)g color:(UIColor *)color width:(float)w
{
    const float x = c.x, y = c.y;
    UIBezierPath *p = [UIBezierPath bezierPath];
    [p moveToPoint:CGPointMake(x - g * 0.8f, y + g * 0.85f)];
    [p addLineToPoint:CGPointMake(x - g * 0.8f, y - g * 0.15f)];
    [p addLineToPoint:CGPointMake(x - g * 0.45f, y - g * 0.85f)];
    [p addLineToPoint:CGPointMake(x + g * 0.8f, y - g * 0.85f)];
    [p addLineToPoint:CGPointMake(x + g * 0.8f, y + g * 0.85f)];
    [p closePath];
    [self strokePath:p color:color width:w];
    UIBezierPath *win = [UIBezierPath bezierPath];
    [win moveToPoint:CGPointMake(x - g * 0.38f, y - g * 0.12f)];
    [win addLineToPoint:CGPointMake(x - g * 0.2f, y - g * 0.55f)];
    [win addLineToPoint:CGPointMake(x + g * 0.45f, y - g * 0.55f)];
    [win addLineToPoint:CGPointMake(x + g * 0.45f, y - g * 0.12f)];
    [win closePath];
    [self strokePath:win color:color width:w];
    [self line:CGPointMake(x + g * 0.05f, y + g * 0.25f) to:CGPointMake(x + g * 0.5f, y + g * 0.25f) color:color width:w];
}

// a shoulder / Select / Start button: a tab slanted outwards, an accent bar along its bottom edge
- (void)drawTab:(const Ctl &)c index:(int)i
{
    const bool held = _pressed[i] != 0;
    const float x = c.cx, y = c.cy, rr = c.r, h = rr * 0.6f, sl = rr * 0.32f, lw = 1.6f;
    const float dir = c.cx < self.bounds.size.width / 2 ? 1 : -1; // the slant leans away from the middle
    const uint32_t ac = [self accent:c], glass = palette().glass, ink = palette().ink;
    UIBezierPath *p = [UIBezierPath bezierPath];
    [p moveToPoint:CGPointMake(x - rr + (dir > 0 ? sl : 0), y - h)];
    [p addLineToPoint:CGPointMake(x + rr - (dir < 0 ? sl : 0), y - h)];
    [p addLineToPoint:CGPointMake(x + rr - (dir > 0 ? sl : 0), y + h)];
    [p addLineToPoint:CGPointMake(x - rr + (dir < 0 ? sl : 0), y + h)];
    [p closePath];
    [(held ? [self col:0.85f rgb:ac] : [self col:0.5f rgb:glass]) setFill];
    [p fill];
    [self strokePath:p color:[self col:0.45f rgb:ink] width:lw];
    const float bx0 = x - rr + (dir < 0 ? sl : 0) + rr * 0.25f, bx1 = x + rr - (dir > 0 ? sl : 0) - rr * 0.25f, by = y + h - lw * 1.6f;
    [self line:CGPointMake(bx0, by) to:CGPointMake(bx1, by) color:[self col:held ? 1.0f : 0.9f rgb:held ? ink : ac] width:lw * 2.2f];
    const size_t len = std::strlen(c.label);
    [self text:@(c.label) at:CGPointMake(x, y - h * 0.12f) size:rr * (len > 4 ? 0.3f : 0.62f)
         color:held ? [self col:1.0f rgb:glass] : [self col:0.95f rgb:ink]];
}

// the accelerator lock and AIM: a small hexagon
- (void)drawHex:(const Ctl &)c index:(int)i
{
    const bool held = _pressed[i] != 0;
    const float x = c.cx, y = c.cy, rr = c.r;
    const uint32_t ac = [self accent:c], glass = palette().glass;
    UIBezierPath *p = [UIBezierPath bezierPath];
    for (int k = 0; k < 6; ++k)
    {
        const float a = M_PI / 6 + k * M_PI / 3;
        const CGPoint q = CGPointMake(x + std::cos(a) * rr, y + std::sin(a) * rr);
        k == 0 ? [p moveToPoint:q] : [p addLineToPoint:q];
    }
    [p closePath];
    [(held ? [self col:0.85f rgb:ac] : [self col:0.5f rgb:glass]) setFill];
    [p fill];
    [self strokePath:p color:[self col:0.8f rgb:ac] width:1.6f];
    [self text:@(c.label) at:CGPointMake(x, y) size:rr * (std::strlen(c.label) > 2 ? 0.42f : 0.7f)
         color:held ? [self col:1.0f rgb:glass] : [self col:1.0f rgb:ac]];
}

// the stick: a ring of twelve segments around a faint well, the knob tethered to the centre
- (void)drawStick:(const Ctl &)c
{
    const bool held = _stickSlot >= 0;
    const float x = held ? _stickCx : c.cx, y = held ? _stickCy : c.cy, rr = c.r, lw = 1.6f;
    const uint32_t ac = [self accent:c], glass = palette().glass, ink = palette().ink;
    [self fillCircle:CGPointMake(x, y) r:rr color:[self col:0.3f rgb:glass]];
    for (int k = 0; k < 12; ++k)
    {
        const float a0 = (k * 30 + 5) * M_PI / 180, a1 = (k * 30 + 25) * M_PI / 180;
        UIBezierPath *arc = [UIBezierPath bezierPathWithArcCenter:CGPointMake(x, y) radius:rr startAngle:a0 endAngle:a1 clockwise:YES];
        [self strokePath:arc color:[self col:held ? 0.95f : 0.65f rgb:ac] width:lw * 1.8f];
    }
    [self strokePath:[UIBezierPath bezierPathWithOvalInRect:CGRectMake(x - rr * 0.55f, y - rr * 0.55f, rr * 1.1f, rr * 1.1f)]
               color:[self col:0.25f rgb:ink] width:lw];
    const float k = rr * 0.55f, kx = x + _stickX * k, ky = y + _stickY * k;
    if (held)
        [self line:CGPointMake(x, y) to:CGPointMake(kx, ky) color:[self col:0.6f rgb:ac] width:lw];
    [self fillCircle:CGPointMake(kx, ky) r:rr * 0.4f color:[self col:held ? 0.9f : 0.6f rgb:ac]];
    [self strokePath:[UIBezierPath bezierPathWithOvalInRect:CGRectMake(kx - rr * 0.24f, ky - rr * 0.24f, rr * 0.48f, rr * 0.48f)]
               color:[self col:0.8f rgb:glass] width:lw];
}

// the D-pad: a cross of four rounded arms, each lit while held, a chevron in each
- (void)drawDpad:(const Ctl &)c index:(int)i
{
    const float x = c.cx, y = c.cy, rr = c.r, a = rr * 0.32f, len = rr * 0.95f, lw = 1.6f;
    const uint32_t ac = [self accent:c], glass = palette().glass, ink = palette().ink;
    static const int dirs[4] = {UP, RIGHT, DOWN, LEFT};
    CGContextRef ctx = UIGraphicsGetCurrentContext();
    [[self col:0.5f rgb:glass] setFill];
    UIRectFill(CGRectMake(x - a, y - a, 2 * a, 2 * a));
    for (int k = 0; k < 4; ++k)
    {
        const bool held = (_pressed[i] & dirs[k]) != 0;
        CGContextSaveGState(ctx);
        CGContextTranslateCTM(ctx, x, y);
        CGContextRotateCTM(ctx, k * M_PI / 2);
        CGContextClipToRect(ctx, CGRectMake(-a, -len, 2 * a, len - a));
        UIBezierPath *arm = [UIBezierPath bezierPathWithRoundedRect:CGRectMake(-a, -len, 2 * a, len + a) cornerRadius:a * 0.45f];
        [(held ? [self col:0.9f rgb:ac] : [self col:0.5f rgb:glass]) setFill];
        [arm fill];
        const float cy0 = -len * 0.62f, w = a * 0.45f;
        UIColor *chev = held ? [self col:1.0f rgb:glass] : [self col:0.9f rgb:ink];
        [self line:CGPointMake(-w, cy0 + w * 0.5f) to:CGPointMake(0, cy0 - w * 0.5f) color:chev width:lw];
        [self line:CGPointMake(0, cy0 - w * 0.5f) to:CGPointMake(w, cy0 + w * 0.5f) color:chev width:lw];
        CGContextRestoreGState(ctx);
    }
    UIBezierPath *outline = [UIBezierPath bezierPathWithRoundedRect:CGRectMake(x - a, y - len, 2 * a, 2 * len) cornerRadius:a * 0.45f];
    [outline appendPath:[UIBezierPath bezierPathWithRoundedRect:CGRectMake(x - len, y - a, 2 * len, 2 * a) cornerRadius:a * 0.45f]];
    [self strokePath:outline color:[self col:0.7f rgb:ac] width:lw];
}

// ---- the layout editor ----

// the box of a group's controls
- (CGRect)boxOf:(const std::string &)key
{
    CGRect box = CGRectNull;
    for (const Ctl &c : _c)
        if (keyOf(c) == key)
            box = CGRectUnion(box, CGRectMake(c.cx - c.r, c.cy - c.r, 2 * c.r, 2 * c.r));
    return box;
}

- (void)drawEditOutlines
{
    [[UIColor colorWithWhite:0 alpha:0.28] setFill];
    UIRectFillUsingBlendMode(self.bounds, kCGBlendModeNormal);
    std::vector<std::string> done;
    for (const Ctl &c : _c)
    {
        const std::string k = keyOf(c);
        if (std::find(done.begin(), done.end(), k) != done.end())
            continue;
        done.push_back(k);
        const bool sel = k == _selKey;
        const CGRect b = CGRectInset([self boxOf:k], -4, -4);
        UIBezierPath *p = [UIBezierPath bezierPathWithRoundedRect:b cornerRadius:10];
        const CGFloat dash[2] = {5, 4};
        [p setLineDash:dash count:2 phase:0];
        [self strokePath:p color:sel ? [UIColor colorWithRed:1 green:0.85 blue:0.2 alpha:1] : [UIColor colorWithWhite:1 alpha:0.35]
                   width:sel ? 2.5f : 1.2f];
        if (sel)
        {
            [self text:@(k.c_str()) at:CGPointMake(CGRectGetMidX(b), CGRectGetMinY(b) - 8) size:10
                 color:[UIColor colorWithRed:1 green:0.85 blue:0.2 alpha:1]];
        }
    }
}

- (void)loadXf
{
    _xf.clear();
    NSDictionary *d = [NSUserDefaults.standardUserDefaults dictionaryForKey:[NSString stringWithFormat:@"vcs.touch.layout.%s", _prof.c_str()]];
    for (NSString *k in d)
    {
        NSArray *a = d[k];
        if (![a isKindOfClass:NSArray.class] || a.count < 3)
            continue;
        Xf x;
        x.dx = [a[0] floatValue];
        x.dy = [a[1] floatValue];
        x.s = clampf([a[2] floatValue], XF_MIN, XF_MAX);
        _xf[k.UTF8String] = x;
    }
}

- (void)saveXf
{
    NSString *key = [NSString stringWithFormat:@"vcs.touch.layout.%s", _prof.c_str()];
    NSMutableDictionary *d = [NSMutableDictionary dictionary];
    for (const auto &kv : _xf)
        if (kv.second.dx != 0 || kv.second.dy != 0 || kv.second.s != 1)
            d[@(kv.first.c_str())] = @[ @(kv.second.dx), @(kv.second.dy), @(kv.second.s) ];
    if (d.count)
        [NSUserDefaults.standardUserDefaults setObject:d forKey:key];
    else
        [NSUserDefaults.standardUserDefaults removeObjectForKey:key];
}

// each group moved and scaled about its centre as the player left it, then kept inside the safe area; while editing the
// clamped result is written back (dragging past the edge leaves no dead travel)
- (void)applyXf:(float)L top:(float)T right:(float)R bottom:(float)B
{
    _info.clear();
    std::map<std::string, std::vector<size_t>> groups;
    for (size_t i = 0; i < _c.size(); ++i)
        groups[keyOf(_c[i])].push_back(i);
    for (auto &g : groups)
    {
        float defx = 0, defy = 0;
        for (size_t i : g.second)
        {
            defx += _c[i].cx;
            defy += _c[i].cy;
        }
        defx /= g.second.size();
        defy /= g.second.size();
        Xf x;
        const auto it = _xf.find(g.first);
        if (it != _xf.end())
            x = it->second;
        const float s = clampf(x.s, XF_MIN, XF_MAX);
        float nx = defx + x.dx, ny = defy + x.dy;
        float minx = 1e9f, miny = 1e9f, maxx = -1e9f, maxy = -1e9f;
        for (size_t i : g.second)
        {
            const float rx = (_c[i].cx - defx) * s, ry = (_c[i].cy - defy) * s, r = _c[i].r * s;
            minx = std::min(minx, rx - r);
            maxx = std::max(maxx, rx + r);
            miny = std::min(miny, ry - r);
            maxy = std::max(maxy, ry + r);
        }
        if (maxx - minx <= R - L)
            nx = clampf(nx, L - minx, R - maxx);
        if (maxy - miny <= B - T)
            ny = clampf(ny, T - miny, B - maxy);
        for (size_t i : g.second)
        {
            Ctl &c = _c[i];
            c.cx = nx + (c.cx - defx) * s;
            c.cy = ny + (c.cy - defy) * s;
            c.r *= s;
        }
        _info[g.first] = {defx, defy, nx, ny};
        if (_editing && it != _xf.end())
        {
            it->second.dx = nx - defx;
            it->second.dy = ny - defy;
        }
    }
}

- (void)beginEdit
{
    if (_editing)
        return;
    [self releaseAll]; // nothing stays held into the editor
    _editing = true;
    _selKey.clear();
    _resetArmed = _dragging = false;
    _editTouch = nullptr;
    _pinch.enabled = YES;
    self.hidden = NO;
    [self buildBar];
    std::fprintf(stderr, "[touch] layout editor opened (%s)\n", _prof.c_str());
    [self layout];
    [self updateBar];
    [self setNeedsDisplay];
}

- (void)endEdit
{
    if (!_editing)
        return;
    [self saveXf];
    _editing = false;
    _dragging = false;
    _editTouch = nullptr;
    _pinch.enabled = NO;
    _selKey.clear();
    [_bar removeFromSuperview];
    [self releaseAll];
    [self layout];
    std::fprintf(stderr, "[touch] layout editor closed, saved\n");
}

- (UIButton *)barButton:(NSString *)title action:(SEL)sel
{
    UIButton *b = [UIButton buttonWithType:UIButtonTypeSystem];
    [b setTitle:title forState:UIControlStateNormal];
    [b setTitleColor:UIColor.whiteColor forState:UIControlStateNormal];
    b.titleLabel.font = [UIFont systemFontOfSize:14 weight:UIFontWeightSemibold];
    b.backgroundColor = [UIColor colorWithWhite:1 alpha:0.16];
    b.layer.cornerRadius = 8;
    [b addTarget:self action:sel forControlEvents:UIControlEventTouchUpInside];
    return b;
}

- (void)buildBar
{
    if (!_bar)
    {
        _bar = [[UIView alloc] init];
        _bar.backgroundColor = [UIColor colorWithRed:0.1 green:0.08 blue:0.19 alpha:0.9];
        _bar.layer.cornerRadius = 12;
        _barLabel = [[UILabel alloc] init];
        _barLabel.textColor = UIColor.whiteColor;
        _barLabel.font = [UIFont systemFontOfSize:12 weight:UIFontWeightMedium];
        _barLabel.textAlignment = NSTextAlignmentCenter;
        _barSlider = [[UISlider alloc] init];
        _barSlider.minimumValue = XF_MIN;
        _barSlider.maximumValue = XF_MAX;
        [_barSlider addTarget:self action:@selector(barSlider:) forControlEvents:UIControlEventValueChanged];
        [_barSlider addTarget:self action:@selector(barSliderDone:) forControlEvents:UIControlEventTouchUpInside | UIControlEventTouchUpOutside | UIControlEventTouchCancel];
        _barResetAll = [self barButton:@"Reset all" action:@selector(barResetAll)];
        [_bar addSubview:_barLabel];
        [_bar addSubview:_barSlider];
        [_bar addSubview:[self barButton:@"Reset" action:@selector(barReset)]];
        [_bar addSubview:_barResetAll];
        [_bar addSubview:[self barButton:@"Move bar" action:@selector(barMove)]];
        [_bar addSubview:[self barButton:@"Done" action:@selector(barDone)]];
    }
    [self addSubview:_bar];
    [self layoutBar];
}

- (void)layoutBar
{
    if (!_bar)
        return;
    const CGSize sz = self.bounds.size;
    const UIEdgeInsets si = self.safeAreaInsets;
    const float bw = std::min<float>(sz.width - si.left - si.right - 24, 500), bh = 96;
    float y;
    if (_barPos == 1)
        y = si.top + 8;
    else if (_barPos == 2)
        y = sz.height - si.bottom - bh - 8;
    else
        y = _portrait ? (_frameBottom + sz.height - si.bottom - bh) / 2 : (sz.height - bh) / 2;
    _bar.frame = CGRectMake((sz.width - bw) / 2, y, bw, bh);
    _barLabel.frame = CGRectMake(8, 6, bw - 16, 18);
    _barSlider.frame = CGRectMake(14, 26, bw - 28, 30);
    NSArray<UIView *> *b = [_bar.subviews filteredArrayUsingPredicate:[NSPredicate predicateWithBlock:^BOOL(UIView *v, NSDictionary *) {
                                return [v isKindOfClass:UIButton.class];
                            }]];
    const float gap = 6, w = (bw - 16 - gap * (b.count - 1)) / b.count;
    for (NSUInteger i = 0; i < b.count; ++i)
        b[i].frame = CGRectMake(8 + i * (w + gap), 60, w, 30);
}

- (void)updateBar
{
    const bool sel = !_selKey.empty();
    _barSlider.enabled = sel;
    _barSlider.value = sel && _xf.count(_selKey) ? _xf[_selKey].s : 1.0f;
    _barLabel.text = sel ? [NSString stringWithFormat:@"%s: drag to move, pinch or slide to resize (%d%%)", _selKey.c_str(),
                                                      static_cast<int>(std::lround(_barSlider.value * 100))]
                         : @"Tap a control to select it; drag to move it";
    [_barResetAll setTitle:_resetArmed ? @"Sure?" : @"Reset all" forState:UIControlStateNormal];
}

- (void)setScaleOfSelection:(float)s
{
    if (_selKey.empty())
        return;
    _xf[_selKey].s = clampf(s, XF_MIN, XF_MAX); // a new entry starts at the default place (dx = dy = 0)
    [self layout];
    [self updateBar];
}

- (void)barSlider:(UISlider *)sl
{
    _resetArmed = false;
    [self setScaleOfSelection:sl.value];
}
- (void)barSliderDone:(UISlider *)sl { [self saveXf]; }

- (void)pinched:(UIPinchGestureRecognizer *)g
{
    if (!_editing || _selKey.empty())
        return;
    if (g.state == UIGestureRecognizerStateBegan)
        _pinchBase = _xf.count(_selKey) ? _xf[_selKey].s : 1.0f;
    else if (g.state == UIGestureRecognizerStateChanged)
    {
        _resetArmed = false;
        [self setScaleOfSelection:_pinchBase * static_cast<float>(g.scale)];
    }
    else if (g.state == UIGestureRecognizerStateEnded || g.state == UIGestureRecognizerStateCancelled)
        [self saveXf];
}

- (void)barReset
{
    _resetArmed = false;
    if (!_selKey.empty())
    {
        _xf.erase(_selKey);
        [self saveXf];
        [self layout];
    }
    [self updateBar];
}

- (void)barResetAll
{
    if (!_resetArmed)
    {
        _resetArmed = true; // tap twice
        [self updateBar];
        return;
    }
    _resetArmed = false;
    _xf.clear();
    [self saveXf];
    [self layout];
    [self updateBar];
    std::fprintf(stderr, "[touch] layout %s reset\n", _prof.c_str());
}

- (void)barMove
{
    _barPos = (_barPos + 1) % 3;
    [self layoutBar];
}

- (void)barDone { [self endEdit]; }

- (void)editBegan:(NSSet<UITouch *> *)touches
{
    for (UITouch *t in touches)
    {
        if (_editTouch) // one finger drags; a second is the pinch's
            continue;
        const CGPoint p = [t locationInView:self];
        const int i = [self hit:p];
        _resetArmed = false;
        if (i < 0)
        {
            _selKey.clear();
        }
        else
        {
            _selKey = keyOf(_c[i]);
            _editTouch = (__bridge void *)t;
            _dragging = true;
            _dragMoved = false;
            _dragStart = p;
            const Info &inf = _info[_selKey];
            _grab = CGPointMake(p.x - inf.curx, p.y - inf.cury);
        }
        [self updateBar];
        [self setNeedsDisplay];
    }
}

- (void)editMoved:(NSSet<UITouch *> *)touches
{
    for (UITouch *t in touches)
    {
        if (!_dragging || _editTouch != (__bridge void *)t || _selKey.empty())
            continue;
        const CGPoint p = [t locationInView:self];
        if (!_dragMoved && std::hypot(p.x - _dragStart.x, p.y - _dragStart.y) < 4) // a tap does not nudge
            continue;
        _dragMoved = true;
        const Info inf = _info[_selKey];
        Xf &x = _xf[_selKey];
        x.dx = p.x - _grab.x - inf.defx;
        x.dy = p.y - _grab.y - inf.defy;
        [self layout]; // keeps it inside the safe area and writes the clamped place back
    }
}

- (void)editEnded:(NSSet<UITouch *> *)touches
{
    for (UITouch *t in touches)
        if (_editTouch == (__bridge void *)t)
        {
            _editTouch = nullptr;
            _dragging = false;
            if (_dragMoved)
                [self saveXf];
            _dragMoved = false;
        }
}

- (void)dealloc { [_link invalidate]; }

@end

// ---- the install on the game's window ----

namespace
{
    VcsTouchView *g_view = nil;
    std::atomic<bool> g_installRequested{false};

    UIWindow *gameWindow()
    {
        UIApplication *app = UIApplication.sharedApplication;
        for (UIScene *scene in app.connectedScenes)
            if ([scene isKindOfClass:UIWindowScene.class])
            {
                UIWindowScene *ws = (UIWindowScene *)scene;
                for (UIWindow *w in ws.windows)
                    if (w.rootViewController && !w.hidden && w.windowLevel == UIWindowLevelNormal)
                        return w;
            }
        return nil;
    }

    // main thread: the overlay is on the game's window's view (again, when SDL made a new window)
    void attach()
    {
        UIWindow *window = gameWindow();
        if (!window)
            return;
        UIView *host = window.rootViewController.view;
        if (!g_view)
        {
            g_view = [[VcsTouchView alloc] initWithFrame:host.bounds];
            std::fprintf(stderr, "[touch] on-screen controls: %s (opacity %.2f, size %.2f)\n",
                         vcs_ios::touchMode() == vcs_ios::TouchMode::On    ? "On"
                         : vcs_ios::touchMode() == vcs_ios::TouchMode::Off ? "Off"
                                                                            : "Auto",
                         vcs_ios::touchOpacity(), vcs_ios::touchScale());
        }
        if (g_view.superview != host)
        {
            [g_view removeFromSuperview];
            g_view.frame = host.bounds;
            [host addSubview:g_view];
        }
        else if (host.subviews.lastObject != g_view)
            [host bringSubviewToFront:g_view];
    }
}

namespace vcs_ios
{
    // From touchHostFrame (ios_touch_state.cpp), every host frame on the game thread: the UIKit work goes to the main queue,
    // and the display link keeps the overlay attached afterwards
    void touchOverlayEnsure()
    {
        if (g_installRequested.exchange(true))
            return;
        if ([NSThread isMainThread])
            attach();
        else
            dispatch_async(dispatch_get_main_queue(), ^{ attach(); });
        // SDL may make another window later (a resolution change): look again now and then
        static dispatch_source_t timer;
        dispatch_async(dispatch_get_main_queue(), ^{
            timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
            dispatch_source_set_timer(timer, dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), NSEC_PER_SEC, NSEC_PER_SEC / 10);
            dispatch_source_set_event_handler(timer, ^{ attach(); });
            dispatch_resume(timer);
        });
    }
}
