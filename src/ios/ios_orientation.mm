// [ios] See ios_orientation.h. SDL's view controller answers supportedInterfaceOrientations from SDL_HINT_ORIENTATIONS each time it is
// asked; this makes iOS ask. Before the game's window exists there is nothing to do: the first answer is right already.
#import <UIKit/UIKit.h>

#include "ios/ios_orientation.h"

namespace sa_ios
{
    void orientationsChanged()
    {
        for (UIScene *scene in UIApplication.sharedApplication.connectedScenes)
            if ([scene isKindOfClass:UIWindowScene.class])
                for (UIWindow *window in static_cast<UIWindowScene *>(scene).windows)
                    [window.rootViewController setNeedsUpdateOfSupportedInterfaceOrientations];
    }
}
