// [ios] The ways the app may be held changed (platform/orientation.cpp).
#pragma once

namespace sa_ios
{
    void orientationsChanged(); // main thread: iOS asks SDL's view controllers for them again and turns the picture
}
