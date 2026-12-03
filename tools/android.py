#!/usr/bin/env python3
"""[android] Build, install and run the Android app (docs/ANDROID.md).

    python3 tools/android.py build [--release]   # SDL's Java sources, then Gradle: build/android/gradle/outputs/apk/...
                                                 # --release: signed with your key (VCS_SIGN_STORE / _ALIAS / _PASS)
                                                 # the APK holds no game code (the runtime / game split)
    python3 tools/android.py build --personal    # the personal build instead: the game inside the APK (never share it)
    python3 tools/android.py build-game          # your game library from generated/: build/android/game/libvcs_game.so,
                                                 # to import in the app (Disc > Import game library)
    python3 tools/android.py push-game           # (development) that library straight into the app's folder over adb
    python3 tools/android.py build-game --game lcs --generated <dir>/ee
                                                 # [lcs] Liberty City Stories' library (tools/recompile.py --game lcs --out
                                                 # <dir>): build/android/game-lcs/libvcs_game.so; the same APK runs it
                                                 # (push-game --game lcs: that one onto the phone)
    python3 tools/android.py build --personal --game lcs --generated <dir>/ee
                                                 # [lcs] a personal LCS build in its own tree, build/android-lcs
                                                 # (install --personal --game lcs)
    python3 tools/android.py install [--release] # adb install to the phone's main user (never a work profile)
    python3 tools/android.py run                 # start the app and follow its log (adb logcat -s vcs SDL)
    python3 tools/android.py all [--release]     # build + install + run
    python3 tools/android.py log                 # only the log
    python3 tools/android.py preflight           # [android] check the tools (SDK, NDK, CMake, glslang, git, JDK) and the
                                                 # path length; build / build-game run it first
    python3 tools/android.py setup [--apk] [--yes] [--accept-android-licenses] [--dry-run]
                                                 # [android] fetch what preflight finds missing (tools/toolchain_fetch.py:
                                                 # asks first, into ~/.vcs-toolchain; --dry-run: URLs and sizes only)

The player's own app (docs/ANDROID.md "Build the app from the launcher"; nothing built is shared, you build and sign yours):
    python3 tools/android.py apk [--debug-key]   # the runtime-only APK, signed with YOUR key (made for you if you ask:
                                                 # keygen --auto), else with this machine's debug key: the file says so
                                                 # (-debugsigned). build/android/out/GTAStoriesRecompiled-<version>[...].apk.
                                                 # Stops if any game code is inside (the runtime-only guard)
    python3 tools/android.py keygen --auto [--json]    # your key: random password in the OS keychain, outside every repo
    python3 tools/android.py key-status [--json]       # is there a key, which certificate, is its password readable
    python3 tools/android.py key-backup --to DIR [--with-password] [--json]
    python3 tools/android.py doctor [--json]           # every tool, licence and phone with the command that fixes it
    python3 tools/android.py licences [--json]         # the Android SDK licences still to accept (texts)
    python3 tools/android.py accept-licences           # accept them (only after reading; never done silently)
    python3 tools/android.py setup [--json] [--progress json] [--accept-licences]   # also: fetch the missing tools
    python3 tools/phone.py install | status | devices | pair | connect     # the phone (tools/phone.py)
    python3 tools/android_apk.py [--auto-key]          # the launcher's "Build the app" task: stages, @vcs events, result

`setup` fetches whatever of the following is missing (not Python, and git only on Windows).
Needs the Android SDK (ANDROID_HOME, else ~/Library/Android/sdk, ~/Android/Sdk, %LOCALAPPDATA%\\Android\\Sdk or the
toolchain folder ~/.vcs-toolchain/android-sdk) with
NDK 28.2.13676358 and CMake 3.31.5 (sdkmanager "ndk;28.2.13676358" "cmake;3.31.5"), git and glslangValidator (the
Vulkan shaders: VCS_GLSLANG, PATH, the Vulkan SDK's bin, or the copy the macOS build makes); build also needs a JDK 17+
and a POSIX sh for FFmpeg's configure (the movies; built once into build/android/ffmpeg - on Windows Git for Windows'
sh, found next to git; without one the APK builds without movies).
The APK never needs generated code: build-game needs it (python3 tools/recompile.py <your iso> first).
Windows, macOS and Linux (x86-64 hosts, as the NDK; Apple Silicon through the NDK's universal binaries).
"""
import argparse
import glob
import gzip
import json
import os
import re
import shutil
import subprocess
import sys

# [android] Python's Windows embeddable build (the old bundle's python\) does not put the script's folder on sys.path (#27)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ANDROID = os.path.join(ROOT, "android")
OUT = os.path.join(ROOT, "build", "android")
import app_ids  # noqa: E402  (the application id, the file names; checked against build.gradle by android_tools_check.py)
import android_pins as pins  # noqa: E402

PACKAGE = app_ids.ANDROID_APP_ID  # the application id (com.batinium.gtastories); the Java package is app_ids.JAVA_PACKAGE
# the activity's class is in the Java package, not under the application id: `am start -n <id>/.X` would look in the wrong one
ACTIVITY = PACKAGE + "/" + app_ids.JAVA_PACKAGE + "." + app_ids.LAUNCHER_ACTIVITY


def fail(message):
    print("[android] " + message, file=sys.stderr)
    sys.exit(1)


def run(cmd, **kw):
    print("[android] $ " + " ".join(cmd[:6]) + (" ..." if len(cmd) > 6 else ""), flush=True)
    r = subprocess.run(cmd, **kw)
    if r.returncode != 0:
        fail("failed (%d): %s" % (r.returncode, cmd[0]))
    return r


WINDOWS = os.name == "nt"


def exe(path):
    """`path` with the host's executable suffix."""
    return path + ".exe" if WINDOWS else path


def cmake_path(path):
    """A path for a CMake -D value: forward slashes (a backslash starts an escape in CMake's strings)."""
    return path.replace("\\", "/")


def sdk_dir():
    """The SDK the build uses: tools/preflight.py's choice (ANDROID_HOME, ANDROID_SDK_ROOT, Android Studio's folders,
    the toolchain folder tools/toolchain_fetch.py fills; the first with NDK + CMake wins)."""
    import preflight
    found = preflight.find_sdk(preflight.Host())
    if found:
        return found
    fail("no Android SDK: python3 tools/android.py setup fetches one (or set ANDROID_HOME; Android Studio puts it in "
         "~/Library/Android/sdk, ~/Android/Sdk or %LOCALAPPDATA%\\Android\\Sdk)")


def adb():
    if os.environ.get("VCS_ADB"):
        return os.environ["VCS_ADB"]
    path = exe(os.path.join(sdk_dir(), "platform-tools", "adb"))
    return path if os.path.exists(path) else (shutil.which("adb") or fail("no adb (platform-tools)"))


def sdl_tag():
    """The SDL3 release src/platform/CMakeLists.txt fetches: the Java side must be the same version as the C side."""
    with open(os.path.join(ROOT, "src", "platform", "CMakeLists.txt"), encoding="utf-8") as f:
        text = f.read()
    m = re.search(r'FetchContent_Declare\(\s*SDL3\b.*?GIT_TAG\s+"([^"]+)"', text, re.S)
    if not m:
        fail("no SDL3 GIT_TAG in src/platform/CMakeLists.txt")
    return m.group(1)


def saved_sdl_archive(tag):
    """[offline] SDL3's source release saved by hand in the toolchain folder's downloads/ with the pinned SHA-256
    (tools/toolchain_fetch.py SDL_SOURCE; docs/MANUAL_INSTALL.md "Phone tools by hand"), else None."""
    import preflight
    import toolchain_fetch as tf
    if tag != tf.SDL_TAG:
        return None
    url, sha, _size = tf.SDL_SOURCE
    path = os.path.join(preflight.toolchain_dir(preflight.Host()), "downloads", url.rsplit("/", 1)[-1])
    return path if os.path.isfile(path) and tf.hash_file(path, sha) == sha else None


def unpack_sdl(archive, dest):
    import toolchain_fetch as tf
    tf.unpack(archive, dest, strip_top=True)


def fetch_sdl():
    tag = sdl_tag()
    dest = os.path.join(OUT, "SDL-" + tag)
    if not os.path.isdir(os.path.join(dest, "android-project")):
        saved = saved_sdl_archive(tag)
        if saved:
            print("[android] SDL3 %s: using %s, saved by hand (SHA-256 checked, no download)" % (tag, saved))
            os.makedirs(OUT, exist_ok=True)
            unpack_sdl(saved, dest)
            return dest
        os.makedirs(OUT, exist_ok=True)
        run(["git", "clone", "--quiet", "--depth", "1", "-b", tag, "https://github.com/libsdl-org/SDL.git", dest])
    return dest


def glslang():
    """VCS_GLSLANG, the Vulkan SDK's, the macOS build's own copy (tools/shader_tools.py), PATH, or the toolchain
    folder's (tools/preflight.py find_glslang: the same order preflight checks)."""
    import preflight
    found = preflight.find_glslang(preflight.Host(), ROOT)
    if not found:
        fail("no glslangValidator: python3 tools/android.py setup fetches it (or brew install glslang / apt install "
             "glslang-tools / the Vulkan SDK on Windows, or VCS_GLSLANG=<path>)")
    return found


SIGN_VARS = ("VCS_SIGN_STORE", "VCS_SIGN_ALIAS", "VCS_SIGN_PASS")


def signing_env(allow_debug=False):
    """(env for Gradle, "own" | "debug"): the signing key. Yours, named by VCS_SIGN_* in the environment, else the key
    `keygen --auto` made (kept outside every repository, its password in the system's credential store); with neither, the
    debug key (allow_debug) or a plain-words stop. The password goes into Gradle's environment only, never a command line."""
    import android_keys
    if os.environ.get("VCS_SIGN_STORE"):
        missing = [v for v in SIGN_VARS if not os.environ.get(v)]
        if not os.path.isfile(os.environ["VCS_SIGN_STORE"]):
            missing.append("VCS_SIGN_STORE: no file " + os.environ["VCS_SIGN_STORE"])
        if missing:
            fail("your signing key in the environment is incomplete: " + ", ".join(missing) + " (docs/ANDROID.md, Release signing)")
        return {v: os.environ[v] for v in SIGN_VARS}, "own"
    try:
        return android_keys.credentials(), "own"
    except android_keys.KeyError_ as e:
        if allow_debug:
            return {}, "debug"
        fail(str(e))


def check_signing():
    """--release without a key: say so before the long build."""
    signing_env()


RUNTIME_FORBIDDEN = ("libvcs_game.so", "lossless.dll", ".iso", "slus_", "/generated/")


def check_runtime(apk):
    """The runtime-only guard (AGENTS.md rules 1-2): the APK must hold no game code: no game library, no libstories_*.so,
    no disc, and a libmain.so without recompiled functions (their FUN_00xxxxxx_0x names). Raises SystemExit if it does."""
    import zipfile
    problems = []
    with zipfile.ZipFile(apk) as z:
        names = z.namelist()
        for n in names:
            low = n.lower()
            if any(low.endswith(f) or f in low for f in RUNTIME_FORBIDDEN) or re.search(r"lib/[^/]+/libstories_\w+\.so$", low):
                problems.append("%s must not be in the app" % n)
        libs = [n for n in names if n.startswith("lib/") and n.endswith("/libmain.so")]
        if not libs:
            problems.append("no libmain.so: is this the app?")
        for n in libs:
            data = z.read(n)
            hits = len(re.findall(rb"FUN_00[0-9a-f]{6}_0x[0-9a-f]+", data))
            if hits or b"GeneratedFunctionTableInitializer" in data or b"g_ps2RecompiledFunctionTable[" in data:
                problems.append("%s holds recompiled game code (%d function names): a personal build" % (n, hits))
    if problems:
        fail("the app is not runtime-only, so it was not kept: " + "; ".join(problems))
    print("[android] runtime-only check: no game code in %s" % os.path.basename(apk))


PHONEBUILD = os.path.join(OUT, "phonebuild")  # android/app/build.gradle adds its jniLibs/ and assets/


def headers_hash():
    """[phonebuild] src/android/game_abi.cmake's VCS_GAME_HEADERS_HASH: sha256 of the headers' bytes as lowercase hex
    (CMake's file(READ HEX), concatenated), first 16 digits. The phone build stamps its pack with it."""
    with open(os.path.join(ROOT, "src", "android", "game_abi.cmake"), encoding="utf-8") as f:
        text = f.read()
    block = re.search(r"set\(VCS_GAME_INTERFACE_HEADERS(.*?)\)", text, re.S).group(1)
    rt = os.path.join(ROOT, "third_party", "PS2Recomp", "ps2xRuntime")
    hexes = []
    for name in re.findall(r'"([^"]+)"', block):
        path = name.replace("${CMAKE_SOURCE_DIR}", ROOT).replace("${_vcs_rt}", rt)
        with open(path, "rb") as f:
            hexes.append(f.read().hex())
    import hashlib
    return hashlib.sha256("".join(hexes).encode("ascii")).hexdigest()[:16]


def stage_phonebuild():
    """[phonebuild] "Build code pack on this phone": the recompiler and the VU1 translator for arm64 (built with the
    NDK, as jniLibs: libps2recomp.so, libvu1recomp.so, run from nativeLibraryDir), and as assets/phonebuild/: the runtime
    headers the generated code includes (runtime.zip), the NDK's arm64 sysroot (sysroot.zip), each game's recompiler
    config (game/<id>/), the headers hash and the pinned Termux compiler packages (termux.txt). No game code."""
    import zipfile
    sdk = sdk_dir()
    ndk = os.path.join(sdk, "ndk", NDK_VERSION)
    cmake_bin = os.path.join(sdk, "cmake", CMAKE_VERSION, "bin")
    tree = os.path.join(PHONEBUILD, "recomp")
    if not os.path.isfile(os.path.join(tree, "build.ninja")):
        run([exe(os.path.join(cmake_bin, "cmake")), "-S", os.path.join(ROOT, "tools", "phonebuild", "recomp_android"),
             "-B", tree, "-G", "Ninja", "-DCMAKE_MAKE_PROGRAM=" + cmake_path(exe(os.path.join(cmake_bin, "ninja"))),
             "-DCMAKE_TOOLCHAIN_FILE=" + cmake_path(os.path.join(ndk, "build", "cmake", "android.toolchain.cmake")),
             "-DANDROID_ABI=arm64-v8a", "-DANDROID_PLATFORM=android-33", "-DANDROID_STL=c++_static",
             "-DCMAKE_BUILD_TYPE=Release", "-DPS2X_CPU=ARM64"])
    run([exe(os.path.join(cmake_bin, "cmake")), "--build", tree, "--target", "ps2_recomp", "vu1_recomp"])
    libs = os.path.join(PHONEBUILD, "jniLibs", "arm64-v8a")
    os.makedirs(libs, exist_ok=True)
    for src, name in (("ps2xRecomp/ps2_recomp", "libps2recomp.so"), ("vu1_recomp", "libvu1recomp.so")):
        run([ndk_tool(sdk, "llvm-strip"), "-o", os.path.join(libs, name), os.path.join(tree, *src.split("/"))])
    assets = os.path.join(PHONEBUILD, "assets", "phonebuild")
    shutil.rmtree(assets, ignore_errors=True)
    os.makedirs(assets)
    rt = os.path.join(ROOT, "third_party", "PS2Recomp")
    sse2neon = os.path.join(tree, "_deps", "sse2neon-src", "sse2neon.h")
    with zipfile.ZipFile(os.path.join(assets, "runtime.zip"), "w", zipfile.ZIP_DEFLATED) as z:
        for base, prefix in ((os.path.join(rt, "ps2xRuntime", "include"), "ps2xRuntime/include"),
                             (os.path.join(rt, "ps2xIOP", "include"), "ps2xIOP/include"),
                             (os.path.join(rt, "ps2xRuntime", "src", "lib", "Kernel", "Stubs"), "kernel/Stubs")):
            for d, _, files in os.walk(base):
                for f in files:
                    if f.endswith((".h", ".hpp", ".inl")):
                        full = os.path.join(d, f)
                        z.write(full, prefix + "/" + os.path.relpath(full, base).replace(os.sep, "/"))
        for f in ("game_abi.h", "game_library_stamp.cpp"):
            z.write(os.path.join(ROOT, "src", "android", f), "src/android/" + f)
        z.write(sse2neon, "sse2neon.h")
    host = {"darwin": "darwin-x86_64", "win32": "windows-x86_64"}.get(sys.platform, "linux-x86_64")
    llvm = os.path.join(ndk, "toolchains", "llvm", "prebuilt", host)
    sysroot = os.path.join(llvm, "sysroot", "usr")
    other = ("arm-linux-androideabi", "i686-linux-android", "x86_64-linux-android", "riscv64-linux-android")
    with zipfile.ZipFile(os.path.join(assets, "sysroot.zip"), "w", zipfile.ZIP_DEFLATED) as z:
        inc = os.path.join(sysroot, "include")
        for d, dirs, files in os.walk(inc):
            dirs[:] = [x for x in dirs if x not in other]
            for f in files:
                full = os.path.join(d, f)
                z.write(full, "usr/include/" + os.path.relpath(full, inc).replace(os.sep, "/"))
        lib33 = os.path.join(sysroot, "lib", "aarch64-linux-android", "33")
        for f in ("crtbegin_so.o", "crtend_so.o", "libc.so", "libm.so", "libdl.so", "liblog.so"):
            z.write(os.path.join(lib33, f), "usr/lib/aarch64-linux-android/33/" + f)
        clang_lib = os.path.join(llvm, "lib", "clang")
        unwind = os.path.join(clang_lib, os.listdir(clang_lib)[0], "lib", "linux", "aarch64", "libunwind.a")
        z.write(unwind, "usr/lib/aarch64-linux-android/libunwind.a")
        builtins = os.path.join(os.path.dirname(os.path.dirname(unwind)), "libclang_rt.builtins-aarch64-android.a")
        z.write(builtins, "usr/lib/aarch64-linux-android/libclang_rt.builtins-aarch64-android.a")
        notice = os.path.join(ndk, "NOTICE")
        if os.path.isfile(notice):
            z.write(notice, "NOTICE.ndk.txt")
    for game in GAMES:
        dest = os.path.join(assets, "game", game)
        os.makedirs(dest)
        for f in (game + ".toml", "functions.csv", "vu1_uploads.txt"):
            src = os.path.join(ROOT, "game", game, f)
            if os.path.isfile(src):
                shutil.copyfile(src, os.path.join(dest, f))
    with open(os.path.join(assets, "headers_hash.txt"), "w", encoding="ascii") as f:
        f.write(headers_hash() + chr(10))
    shutil.copyfile(os.path.join(ROOT, "tools", "phonebuild", "termux_packages.txt"), os.path.join(assets, "termux.txt"))
    print("[android] phone build files staged in " + PHONEBUILD)


def build(release, personal=False, game="vcs", generated=None, stories=False, allow_debug_key=False):
    key_env, signed = {}, "debug"
    if release:
        key_env, signed = signing_env(allow_debug_key)
        release = signed == "own"  # no key and --debug-key: the debug build, named -debugsigned
    if stories:  # [stories] both games' libstories_<game>.so packaged: a personal build of its own (build/android-stories)
        missing = [p for p in (stories_library(g) for g in GAMES) if not os.path.isfile(p)]
        if missing:
            fail("--stories needs both games built for it first (build-game --game lcs --stories, build-game --game vcs "
                 "--stories): missing " + ", ".join(missing))
    gen = generated_dir(game, generated)
    if personal and not os.path.isfile(os.path.join(gen, "register_functions.cpp")):
        fail("--personal needs the generated code in %s (%s)" % (gen, RECOMPILE_HINT[game]))
    if not personal and game != "vcs":
        print("[android] note: the runtime APK is the same for every game (the game library names its game); "
              "--game only changes build-game / push-game and --personal")
    sdk = sdk_dir()
    with open(os.path.join(ANDROID, "local.properties"), "w", encoding="utf-8") as f:
        f.write("sdk.dir=" + sdk.replace("\\", "\\\\") + "\n")
    sdl = fetch_sdl()
    gradlew = os.path.join(ANDROID, "gradlew.bat" if WINDOWS else "gradlew")
    task = "assembleRelease" if release else "assembleDebug"
    props = ["-PvcsBundleGame=" + ("true" if personal else "false")]
    if personal:  # [lcs] the bundled game, its generated code and its own build tree
        props += ["-PvcsGame=" + game, "-PvcsGeneratedDir=" + cmake_path(gen),
                  "-PvcsOutDir=" + cmake_path(out_dir(game, personal))]
    elif stories:
        props += ["-PvcsStoriesLibs=" + cmake_path(STORIES_LIBS), "-PvcsOutDir=" + cmake_path(STORIES_OUT)]
    stage_phonebuild()  # [phonebuild] the on-phone code pack build's tools and files (docs/PHONE_BUILD.md)
    # your key goes to Gradle's environment only; another VCS_SIGN_* from this shell is not passed on by accident
    env = {k: v for k, v in os.environ.items() if k not in SIGN_VARS}
    env.update(key_env)
    run([gradlew, "-p", ANDROID, task, "-PvcsSdlDir=" + sdl, "-PvcsGlslang=" + glslang()] + props + ["--console=plain"], env=env)
    print("[android] ok: " + apk_path(release, game, personal, stories))
    if personal or stories:
        print("[android] a PERSONAL build: this APK contains game code from your disc. Never share it.")
        return None
    return finish_runtime_apk(apk_path(release, game, personal, stories), "own" if release else "debug")


def finish_runtime_apk(built, signed):
    """The runtime-only guard, then the file under its own name: build/android/out/GTAStoriesRecompiled-<version>[-debugsigned].apk."""
    check_runtime(built)
    dst_dir = os.path.join(OUT, "out")
    os.makedirs(dst_dir, exist_ok=True)
    dst = os.path.join(dst_dir, app_ids.apk_file(app_ids.app_version(), signed))
    shutil.copyfile(built, dst)
    print("[android] APK: %s (%.1f MB, signed with %s)" % (dst, os.path.getsize(dst) / 1e6,
                                                         "your key" if signed == "own" else "this machine's debug key"))
    if signed == "debug":
        print("[android] debug-signed: fine for your own phone. A later build signed with another key cannot update it "
              "(python3 tools/android.py keygen --auto makes your key).")
    return dst


NDK_VERSION = pins.NDK_VERSION
CMAKE_VERSION = pins.CMAKE_VERSION
GENERATED = os.path.join(ROOT, "generated", "ee")
GAMES = ("vcs", "lcs")  # [lcs] CMake VCS_GAME; src/disc/known_games.h
RECOMPILE_HINT = {"vcs": "python3 tools/build.py --recompile <your iso>",
                  "lcs": "python3 tools/recompile.py --game lcs --out <dir> <your LCS iso>, then --generated <dir>/ee"}


def generated_dir(game, override=None):
    """[lcs] The game's generated EE code: --generated, else generated/ee (VCS) or generated-<game>/ee."""
    if override:
        return os.path.abspath(override)
    return GENERATED if game == "vcs" else os.path.join(ROOT, "generated-" + game, "ee")


def game_dir(game):
    """[lcs] Each game's library tree: build/android/game (VCS, as before), build/android/game-lcs."""
    return os.path.join(OUT, "game" if game == "vcs" else "game-" + game)


def game_library(game):
    return os.path.join(game_dir(game), "libvcs_game.so")


def out_dir(game, personal):
    """[lcs] Gradle's folder: build/android; a personal build of another game has its own (build/android-lcs), so the
    two don't rebuild over each other. The runtime APK is the same for every game: build/android."""
    return OUT if game == "vcs" or not personal else OUT + "-" + game


def ndk_tool(sdk, name):
    ndk = os.path.join(sdk, "ndk", NDK_VERSION)
    host = {"darwin": "darwin-x86_64", "win32": "windows-x86_64"}.get(sys.platform, "linux-x86_64")
    path = exe(os.path.join(ndk, "toolchains", "llvm", "prebuilt", host, "bin", name))
    return path if os.path.exists(path) else fail("no %s in NDK %s (%s)" % (name, NDK_VERSION, path))


def build_game(game="vcs", generated=None):
    """The player's game library: the generated code (generated/ee, generated/vu1) compiled with the NDK as
    libvcs_game.so, linked against the runtime's libmain.so (built here too, the same sources as the APK's). Its
    interface stamp (src/android/game_abi.h) must match the APK's: build it from the source of the APK's version.
    [lcs] The stamp also names the game (VCS_GAME): the same APK then boots that game's ELF from the disc."""
    gen = generated_dir(game, generated)
    if not os.path.isfile(os.path.join(gen, "register_functions.cpp")):
        fail("no generated code in %s: %s first" % (gen, RECOMPILE_HINT[game]))
    sdk = sdk_dir()
    ndk = os.path.join(sdk, "ndk", NDK_VERSION)
    cmake_bin = os.path.join(sdk, "cmake", CMAKE_VERSION, "bin")
    cmake = exe(os.path.join(cmake_bin, "cmake"))
    ninja = exe(os.path.join(cmake_bin, "ninja"))  # the SDK's CMake package brings its Ninja
    for path, what in ((ndk, "NDK " + NDK_VERSION), (cmake, "CMake " + CMAKE_VERSION), (ninja, "Ninja (CMake package)")):
        if not os.path.exists(path):
            fail("no %s in the SDK (sdkmanager \"ndk;%s\" \"cmake;%s\")" % (what, NDK_VERSION, CMAKE_VERSION))
    sdl = fetch_sdl()
    tree = os.path.join(game_dir(game), "cmake")
    os.makedirs(tree, exist_ok=True)
    # the same configuration as the APK's (android/app/build.gradle), plus the game library
    if WINDOWS and len(tree) > 60:
        print("[android] note: %s is a long path; if the build fails on a missing file, clone the repository to a "
              "short folder such as C:\\vcs (Windows' 260-character path limit)" % tree)
    run([cmake, "-S", ROOT, "-B", tree, "-G", "Ninja", "-DCMAKE_MAKE_PROGRAM=" + cmake_path(ninja),
         "-DCMAKE_TOOLCHAIN_FILE=" + cmake_path(os.path.join(ndk, "build", "cmake", "android.toolchain.cmake")),
         "-DANDROID_ABI=arm64-v8a", "-DANDROID_PLATFORM=android-33", "-DANDROID_STL=c++_shared",
         "-DCMAKE_BUILD_TYPE=Release", "-DVCS_GLSLANG=" + cmake_path(glslang()),
         "-DFETCHCONTENT_SOURCE_DIR_SDL3=" + cmake_path(sdl),
         "-DPS2X_LTO=OFF", "-DPS2X_CPU=ARM64", "-DPS2X_ENABLE_AGRESSIVE_LOGS=OFF",
         "-DVCS_ANDROID_BUNDLE_GAME=OFF", "-DVCS_ANDROID_GAME_LIBRARY=ON",
         # the libmain.so built here is only linked against (the APK brings its own): no FFmpeg build for the player
         "-DPS2X_ENABLE_FFMPEG=OFF",
         "-DVCS_GAME=" + game, "-DVCS_GENERATED_DIR=" + cmake_path(gen)])
    run([cmake, "--build", tree, "--target", "ps2GameLibrary"])
    built = os.path.join(tree, "third_party", "PS2Recomp", "ps2xRuntime", "libvcs_game.so")
    if not os.path.isfile(built):
        fail("the build made no " + built)
    # symbols for the dynamic linker stay (dladdr, the crash handler); the rest goes
    library = game_library(game)
    run([ndk_tool(sdk, "llvm-strip"), "--strip-unneeded", "-o", library, built])
    print("[android] ok: %s (%s, %d MB)" % (library, game, os.path.getsize(library) >> 20))
    # [lcs] the same, gzipped: the launcher's import takes either (a third of the size: chat apps' file limits)
    with open(library, "rb") as src, gzip.open(library + ".gz", "wb", compresslevel=9) as dst:
        shutil.copyfileobj(src, dst, 1 << 20)
    print("[android] ok: %s.gz (%d MB)" % (library, os.path.getsize(library + ".gz") >> 20))
    print("[android] your game library: game code from your disc, for your own phone only. Copy it to the phone and "
          "import it in the app (Disc > Import game library), or: python3 tools/android.py push-game")


STORIES_OUT = os.path.join(ROOT, "build", "android-stories")  # [stories] the both-cities APK's Gradle / CMake folder
STORIES_LIBS = os.path.join(OUT, "stories-libs")  # [stories] arm64-v8a/libstories_<game>.so, packaged by build --stories
# [stories] the guest's undefined symbols that may resolve to libmain.so: SDL, and the JNI glue left out of the guest
# (src/platform/CMakeLists.txt: touch_controls, stats, gamepads, power - namespace vcs_android)
STORIES_HOST_IMPORTS = ("SDL_", "_ZN11vcs_android")


def stories_library(game):
    return os.path.join(STORIES_LIBS, "arm64-v8a", "libstories_%s.so" % game)


def dynamic_symbols(sdk, library, defined):
    out = subprocess.run([ndk_tool(sdk, "llvm-nm"), "-D", "--defined-only" if defined else "--undefined-only",
                          "--format=just-symbols", library], capture_output=True, text=True, check=True).stdout
    return {line.strip() for line in out.splitlines() if line.strip()}


def build_game_stories(game="vcs", generated=None):
    """[stories] Both cities on Android (docs/ANDROID.md "Both cities on Android"): the game as libstories_<game>.so, a
    whole runtime with the generated code inside, everything local but stories_game_main (src/stories/game_so.map), SDL
    and the JNI glue left to the host libmain.so. Game code inside: for your own phone only, never shared."""
    gen = generated_dir(game, generated)
    if not os.path.isfile(os.path.join(gen, "register_functions.cpp")):
        fail("no generated code in %s: %s first" % (gen, RECOMPILE_HINT[game]))
    sdk = sdk_dir()
    ndk = os.path.join(sdk, "ndk", NDK_VERSION)
    cmake_bin = os.path.join(sdk, "cmake", CMAKE_VERSION, "bin")
    cmake = exe(os.path.join(cmake_bin, "cmake"))
    ninja = exe(os.path.join(cmake_bin, "ninja"))
    sdl = fetch_sdl()
    tree = os.path.join(OUT, "stories-" + game)
    os.makedirs(tree, exist_ok=True)
    run([cmake, "-S", ROOT, "-B", tree, "-G", "Ninja", "-DCMAKE_MAKE_PROGRAM=" + cmake_path(ninja),
         "-DCMAKE_TOOLCHAIN_FILE=" + cmake_path(os.path.join(ndk, "build", "cmake", "android.toolchain.cmake")),
         "-DANDROID_ABI=arm64-v8a", "-DANDROID_PLATFORM=android-33", "-DANDROID_STL=c++_shared",
         "-DCMAKE_BUILD_TYPE=Release", "-DVCS_GLSLANG=" + cmake_path(glslang()),
         "-DFETCHCONTENT_SOURCE_DIR_SDL3=" + cmake_path(sdl),
         "-DPS2X_LTO=OFF", "-DPS2X_CPU=ARM64", "-DPS2X_ENABLE_AGRESSIVE_LOGS=OFF",
         "-DVCS_ANDROID_BUNDLE_GAME=OFF", "-DVCS_ANDROID_GAME_LIBRARY=OFF", "-DVCS_ANDROID_STORIES_GUEST=ON",
         "-DPS2X_ENABLE_FFMPEG=OFF", "-DVCS_LSFG=OFF",  # the host's movies / frame generation are not the guest's
         "-DVCS_GAME=" + game, "-DVCS_GENERATED_DIR=" + cmake_path(gen)])
    run([cmake, "--build", tree, "--target", "ps2EntryRunner"])
    built = os.path.join(tree, "third_party", "PS2Recomp", "ps2xRuntime", "libstories_%s.so" % game)
    if not os.path.isfile(built):
        fail("the build made no " + built)
    library = stories_library(game)
    os.makedirs(os.path.dirname(library), exist_ok=True)
    run([ndk_tool(sdk, "llvm-strip"), "--strip-unneeded", "-o", library, built])
    exported = dynamic_symbols(sdk, library, True)
    if exported != {"stories_game_main"}:
        fail("%s exports more than stories_game_main: %s" % (library, ", ".join(sorted(exported - {"stories_game_main"})[:20])))
    # the guest's imports that libmain.so also defines must be SDL's or the glue's: anything else would bind to the
    # host's runtime at load (libmain.so is in the global group)
    hosts = (glob.glob(os.path.join(OUT, "gradle", "intermediates", "cxx", "**", "arm64-v8a", "libmain.so"), recursive=True) +
             glob.glob(os.path.join(STORIES_OUT, "gradle", "intermediates", "cxx", "**", "arm64-v8a", "libmain.so"), recursive=True))
    if hosts:
        host = max(hosts, key=os.path.getmtime)
        wrong = sorted(n for n in dynamic_symbols(sdk, library, False) & dynamic_symbols(sdk, host, True)
                       if not n.startswith(STORIES_HOST_IMPORTS))
        if wrong:
            fail("%s would bind %d of the host's runtime symbols (%s): leave them in the guest" %
                 (library, len(wrong), ", ".join(wrong[:20])))
        print("[android] imports checked against " + host)
    else:
        print("[android] note: no libmain.so built yet (python3 tools/android.py build): imports not checked")
    print("[android] ok: %s (%s, %d MB) - game code from your disc: your own phone only, never share it"
          % (library, game, os.path.getsize(library) >> 20))


def push_game(game="vcs"):
    """Development: the game library into the app's private folder as the launcher's import leaves it (read-only).
    [lcs] Each game its own folder (files/game/<id>/, GameFiles.gameLibrary): the other game's stays."""
    library = game_library(game)
    if not os.path.isfile(library):
        fail("no %s: python3 tools/android.py build-game --game %s first" % (library, game))
    a = adb()
    tmp = "/data/local/tmp/libvcs_game.so"
    run([a, "push", library, tmp])
    lib = "files/game/%s/libvcs_game.so" % game
    script = ("mkdir -p files/game/%s && chmod 644 %s 2>/dev/null; "
              "cp %s %s && chmod 444 %s && rm -f files/game_library_error.txt && ls -l %s"
              % (game, lib, tmp, lib, lib, lib))
    run([a, "shell", "run-as", PACKAGE, "sh", "-c", "'" + script + "'"])
    run([a, "shell", "rm", "-f", tmp])


def apk_path(release, game="vcs", personal=False, stories=False):
    kind = "release" if release else "debug"
    base = STORIES_OUT if stories else out_dir(game, personal)
    return os.path.join(base, "gradle", "outputs", "apk", kind, "app-%s.apk" % kind)


def install(release, game="vcs", personal=False):
    apk = apk_path(release, game, personal)
    if not os.path.exists(apk):
        fail("no %s: build first" % apk)
    # --user 0: the phone's own user, never a work profile (Island / Shelter) that also takes installs
    run([adb(), "install", "-r", "--user", "0", apk])
    if not personal:  # the runtime-only app: the player's own game library goes along when there is one (tools/phone.py)
        import phone
        lib = phone.pack_info(game)
        if lib["present"]:
            phone.push_library(phone.pick_device(), lib["path"], game)


def set_env(pairs):
    """[android] files/env.txt: NAME=value switches the game reads at its start (game_main.cpp), for A/B runs on the
    phone (debug build: run-as). No pairs: show it; "clear": delete it. Takes effect at the next game start."""
    a = adb()
    if not pairs:
        run([a, "shell", "run-as", PACKAGE, "sh", "-c", "'cat files/env.txt 2>/dev/null || echo \"(no files/env.txt)\"'"])
        return
    if pairs == ["clear"]:
        run([a, "shell", "run-as", PACKAGE, "rm", "-f", "files/env.txt"])
        return
    for kv in pairs:
        if "=" not in kv or not kv.split("=", 1)[0].replace("_", "").isalnum() or "'" in kv:
            fail("env: NAME=value pairs (no quotes), or clear: %r" % kv)
    body = "\\n".join(pairs) + "\\n"
    run([a, "shell", "run-as", PACKAGE, "sh", "-c", "'printf \"%s\" > files/env.txt && cat files/env.txt'" % body])

def log():
    subprocess.run([adb(), "logcat", "-v", "time", "-s", "vcs", "SDL", "SDL/APP", "AndroidRuntime", "DEBUG", "libc"])


def start():
    a = adb()
    run([a, "logcat", "-c"])
    run([a, "shell", "am", "start", "--user", "0", "-n", ACTIVITY])
    log()


def say(a, data, text):
    print(json.dumps(data) if a.json else text)


def admin_command(a):
    """keygen --auto, key-status, key-backup, doctor, licences, accept-licences, setup --json, pins: scriptable, no questions."""
    import android_keys
    import mobile_progress

    def stop(msg, code):
        mobile_progress.die("android.py", msg, code)

    try:
        if a.command == "keygen":
            if not a.auto:
                stop("keygen needs --auto (a random password kept in your system's credential store: nobody has to type or remember it)", "usage")
            st = android_keys.keygen_auto(a.keystore)
            st["created_now"] = True
            say(a, {k: st[k] for k in ("keystore", "alias", "fingerprint_sha256", "backup_hint", "password_store", "created_now")},
                "Your key was made: %s\nalias %s, certificate SHA-256 %s\nits password is kept in: %s\n%s"
                % (st["keystore"], st["alias"], st["fingerprint_sha256"], android_keys.password_hint(st["keystore"], st["alias"], st["password_store"]),
                   st["backup_hint"]))
        elif a.command == "key-status":
            st = android_keys.status(a.keystore)
            say(a, st, "%s: %s\ncertificate SHA-256 %s\npassword: %s" % (
                st["keystore"], "present" if st["exists"] else "none yet (python3 tools/android.py keygen --auto)", st["fingerprint_sha256"] or "-",
                "readable (%s)" % st["password_store"] if st["password_available"] else "not available"))
            return 0 if st["exists"] and st["password_available"] else 1
        elif a.command == "key-backup":
            if not a.to:
                stop("key-backup needs --to DIR (a USB stick or a cloud folder; never inside a repository)", "usage")
            r = android_keys.backup(a.to, a.with_password)
            say(a, r, "Copied to %s:\n  %s%s" % (r["backup_dir"], "\n  ".join(r["files"]),
                                                  "" if r["password_exported"] else "\nThe password is not in the copy: see release-key-README.txt for where it is kept (--with-password to include it)."))
        elif a.command == "doctor":
            import android_doctor
            r = android_doctor.report()
            if a.json:
                print(json.dumps(r))
            else:
                android_doctor.print_report(r)
            return 0 if r["ok"] else 1
        elif a.command == "licences":
            import android_doctor
            return android_doctor.main_licences(a.json, a.all_licences)
        elif a.command == "accept-licences":
            import android_doctor
            ok = android_doctor.accept_licences(all_licences=a.all_licences)
            say(a, {"accepted": ok}, "Android SDK licences accepted." if ok else "The licences could not be accepted.")
            return 0 if ok else 1
        elif a.command == "setup":
            import android_doctor
            return android_doctor.setup(a.accept_licences, a.dry_run, a.all_licences)
        elif a.command == "pins":
            print(json.dumps(pins.as_json(), indent=1))
    except android_keys.KeyError_ as e:
        stop(str(e), "key_error")
    except Exception as e:  # android_env.InstallError
        if type(e).__name__ == "InstallError":
            stop(str(e), "install_failed")
        raise
    return 0


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("command", choices=["build", "apk", "build-game", "push-game", "install", "run", "all", "log", "env", "preflight", "setup",
                                       "keygen", "key-status", "key-backup", "doctor", "licences", "accept-licences", "pins"])
    p.add_argument("--release", action="store_true", help="the release APK, signed with your key (VCS_SIGN_STORE, VCS_SIGN_ALIAS, VCS_SIGN_PASS)")
    p.add_argument("--personal", action="store_true", help="build: the game inside the APK (a personal build, never shared)")
    p.add_argument("--stories", action="store_true",
                   help="[stories] build-game: the game as libstories_<game>.so; build: the both-cities APK with both "
                        "(a personal build, never shared; docs/ANDROID.md 'Both cities on Android')")
    p.add_argument("--game", choices=GAMES, default="vcs",
                   help="[lcs] build-game / push-game / --personal: which game (default vcs; lcs = Liberty City Stories)")
    p.add_argument("--generated", help="the game's generated EE code (default generated/ee; generated-lcs/ee for lcs)")
    p.add_argument("--debug-key", action="store_true",
                   help="apk: with no key of yours, sign with this machine's debug key (the file is named -debugsigned)")
    p.add_argument("--auto", action="store_true", help="keygen: no questions: a random password kept in the system's credential store")
    p.add_argument("--keystore", help="keygen / key-status: the key file (default: your user's config folder, outside every repository)")
    p.add_argument("--to", help="key-backup: the folder to copy the key into (never inside a repository)")
    p.add_argument("--with-password", action="store_true", help="key-backup: also write the password (a private file next to the copy)")
    p.add_argument("--json", action="store_true", help="keygen, key-status, key-backup, doctor, licences, setup: machine-readable output")
    p.add_argument("--progress", choices=("text", "json"), default="text", help="json: `@vcs` progress events (the launcher)")
    p.add_argument("--accept-licences", "--accept-licenses", dest="accept_licences", action="store_true",
                   help="setup: you have read and accept the Android SDK licences (only the ones our packages need)")
    p.add_argument("--all-licences", "--all-licenses", dest="all_licences", action="store_true",
                   help="licences / accept-licences / setup: every licence the SDK knows, not only those our packages need")
    p.add_argument("pairs", nargs="*", help="env: NAME=value switches for files/env.txt (none: show it; clear: delete it)")
    import toolchain_fetch  # [android] setup: fetch the missing tools into the toolchain folder
    toolchain_fetch.add_arguments(p)
    a = p.parse_args()
    if a.progress == "json":
        os.environ["VCS_PROGRESS"] = "json"
    if a.accept_licences:
        a.accept_android_licenses = True
    toolchain_fetch.apply_env()  # [android] a fetched toolchain (JDK, glslang, MinGit) is used without any setting
    if a.command in ("keygen", "key-status", "key-backup", "doctor", "licences", "accept-licences", "pins") or \
            (a.command == "setup" and (a.json or a.progress == "json")):
        sys.exit(admin_command(a) or 0)
    if a.command == "setup":
        root = ROOT
        sys.exit(toolchain_fetch.setup(root=root, apk=True, adb=True, yes=a.yes, accept_licenses=a.accept_android_licenses, dry_run=a.dry_run))
    if a.command == "apk":
        a.command, a.release = "build", True
        a.debug_key_ok = True
    if a.command in ("preflight", "build", "all", "build-game"):
        # [android] everything missing, in one message, before the long steps (tools/preflight.py); the JDK only
        # matters to the APK
        import preflight
        apk = a.command != "build-game"
        preflight.require_tools(apk=apk, root=ROOT)
        preflight.require_short_path(ROOT, "apk" if apk else "build-game",
                                     generated_dir=None if apk else generated_dir(a.game, a.generated))
        if a.command == "preflight":
            print("[android] preflight ok: Python, SDK, NDK %s, CMake %s, glslangValidator, git%s; path length fine" % (
                NDK_VERSION, CMAKE_VERSION, ", JDK" if apk else ""))
            return
    if a.command in ("build", "all"):
        build(a.release, a.personal, a.game, a.generated, a.stories, getattr(a, "debug_key_ok", False) or a.debug_key)
    if a.command == "build-game":
        if a.stories:
            build_game_stories(a.game, a.generated)
        else:
            build_game(a.game, a.generated)
    if a.command == "push-game":
        push_game(a.game)
    if a.command in ("install", "all"):
        install(a.release, a.game, a.personal)
    if a.command in ("run", "all"):
        start()
    if a.command == "log":
        log()
    if a.command == "env":
        set_env(a.pairs)


if __name__ == "__main__":
    main()
