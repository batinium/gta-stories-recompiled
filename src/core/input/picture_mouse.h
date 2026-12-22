// [core] Where the mouse is in a game's own picture, for its own menus and maps: the presenter's place of the picture in the window
// taken out, in the units the game draws in. Any thread.
#pragma once

#include "platform/platform.h"
#include "render/presenter.h"

namespace core::picturemouse
{
    enum Button : int
    {
        kLeft = 1,
        kRight = 2,
        kMiddle = 4,
    };

    struct Pointer
    {
        bool valid = false; // over the picture
        float x = 0.0f, y = 0.0f;
        int buttons = 0; // Button, held now
    };

    // `aspect`: of the picture, `frameAspect`: of the game's frame it sits in (present::fitRect); `width` x `height`: what it is drawn in
    inline Pointer mouseInPicture(float aspect, float frameAspect, float width = 640.0f, float height = 448.0f)
    {
        Pointer p;
        float mx = 0.0f, my = 0.0f, x0 = 0.0f, y0 = 0.0f, w = 0.0f, h = 0.0f;
        int windowW = 0, windowH = 0;
        platform::windowSize(windowW, windowH);
        if (!platform::mousePosition(mx, my) || windowW <= 0 || windowH <= 0)
            return p;
        present::fitRect(aspect, frameAspect, static_cast<float>(windowW), static_cast<float>(windowH), x0, y0, w, h);
        if (w <= 1.0f || h <= 1.0f)
            return p;
        p.x = (mx - x0) * width / w;
        p.y = (my - y0) * height / h;
        p.valid = p.x >= 0.0f && p.x < width && p.y >= 0.0f && p.y < height;
        p.buttons = (platform::mouseDown(platform::MOUSE_LEFT) ? kLeft : 0) | (platform::mouseDown(platform::MOUSE_RIGHT) ? kRight : 0) |
                    (platform::mouseDown(platform::MOUSE_MIDDLE) ? kMiddle : 0);
        return p;
    }
}
