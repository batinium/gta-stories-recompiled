// [android] The achievements' HTTPS request and token sealing through the app's Java (AchievementsHttp.java, TokenVault.java).
// installed() is false until AchievementsHttp.init() ran on the activity's Java thread; after it the shared code's two hooks
// (sa_https::setTransport, ach::setSealer) are set by installBackends(), which main calls once at start. Nothing is sent by this.
#pragma once

namespace sa_android_https
{
    // true when the Java side registered its class (AchievementsHttp.nativeInit)
    bool installed();
    // sets sa_https::setTransport and ach::setSealer when installed(); false when not (the achievements then cannot reach a server)
    bool installBackends();
    void installForGame(); // installBackends() for a game's descriptor (android_game.h); says so in the log when it could not
}
