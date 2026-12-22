"""The mobile app's identity, in one place for the tools: the Android application id, the iOS bundle id prefix and the
file names of the packages. All of it is the game's "phone" in tools/games/<game>.json (tools/games.py says what each field is);
android/app/build.gradle reads the same file. The Java package (its namespace, the sources, src/android/*.h) is a separate thing, the
same for every game, and is not read from here."""
import os

import games

GAME = games.load()
PHONE = GAME["phone"]
ANDROID_APP_ID = PHONE["id"]
IOS_BUNDLE_PREFIX = PHONE.get("ios_id", PHONE["id"])   # + ".<your team id>" (tools/ios.py)
IOS_EXECUTABLE = PHONE["files"]  # and the bundle: <name>.app
APK_DEBUG = PHONE["files"] + "-debug.apk"
APP_NAME = PHONE["name"]
# the release key (tools/android_keys.py): its folder in the user's config folder, its alias, whose it is, and the environment
# names of a key the caller brings (the keystore, its password, the alias)
KEY_FOLDER = PHONE["key"]["folder"]
KEY_ALIAS = PHONE["key"]["alias"]
KEY_OWNER = PHONE["key"]["owner"]
KEY_ENV = tuple(PHONE["key"]["env"])
# The release package's file name, like the desktop files': the game, the version, the system and the processor in it, so that people and
# the sites that pick a file by its name find it
APK_RELEASE = GAME.asset(PHONE["apk"])
AAB_RELEASE = APK_RELEASE[:-len("apk")] + "aab"
TITLES = tuple(PHONE.get("titles", {}).get("ids", ()))  # an app with several games has a pack for each
TITLE = os.environ.get("RECOMP_TITLE") or (TITLES[0] if TITLES else "")  # --title of the phone tools
if TITLE and TITLE not in TITLES:
    raise SystemExit("unknown title %r (%s)" % (TITLE, ", ".join(TITLES) or "this app has one game"))
PACK_GAME = TITLE or GAME["id"]  # whose code the pack holds
PACK_NAME = "%s%s-pack.%s" % (PHONE["files"], "-" + TITLE if TITLE else "", PHONE["pack"])
PACK_LIBRARY = "lib%s_game.so" % PACK_GAME  # inside the pack (launcher/model/pack_status.cpp, src/android/pack_loader.cpp)


def has(feature):
    """Whether the app has `feature` (tools/games.py, phone)."""
    return feature in PHONE["features"]
