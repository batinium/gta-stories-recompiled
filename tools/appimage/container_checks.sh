#!/bin/sh
# What was proven in a bare container, x86-64 or ARM64 (docs/LINUX.md "AppImage"): run INSIDE a container that has no compiler, no
# Python and no development files (archlinux:latest as the SteamOS stand-in, debian:12), with the AppImage's contents
# extracted (`X.AppImage --appimage-extract`, no FUSE) at $APPDIR. Driven by tools/appimage_check.py; prints PASS / FAIL lines
# and exits non-zero at the first failure.
#
#   sh container_checks.sh APPDIR STEP...     STEP: tools | deps | polluted | launcher | loads | build | shaders | sdl | ffmpeg | game | run | move
# APPDIR is mounted read-only (the image is read-only too); the move step runs it again from /app2, the same files at a new path.
set -u
APPDIR=$1; shift
export APPDIR
export HOME=${HOME:-/root}
eval "$(grep -E '^APP_[A-Z_]+=' "$APPDIR/AppRun")"  # which game: its folder and launcher
fail() { echo "FAIL: $*"; exit 1; }
pass() { echo "PASS: $*"; }
# a scratch data home (never the person's own), in a folder with a space in its name like RecompLauncher's "Recomp Library".
# AppRun and the steps below use the link without one that tools/sa_paths.py build-home makes
GIVEN_HOME="/work/Recomp Library/h"
mkdir -p "$GIVEN_HOME" || fail "no /work"
SA_HOME=$(SA_HOME="$GIVEN_HOME" "$APPDIR/usr/lib/sa-tools/python/bin/python3" -I -B "$APPDIR/usr/share/$APP_FOLDER/source/tools/sa_paths.py" build-home)
case $SA_HOME in ""|*" "*) fail "sa_paths.py build-home gave '$SA_HOME'" ;; esac
[ "$(readlink -f "$SA_HOME")" = "$GIVEN_HOME" ] || fail "$SA_HOME is not $GIVEN_HOME"
export SA_HOME SA_HOME_DEFAULT=$SA_HOME
# SteamOS ships without the C headers Arch and Debian's base can have: a build that reads them works here and fails on a Deck
if [ -f /.dockerenv ] && [ -f /usr/include/stdio.h ]; then rm -rf /usr/include/* 2>/dev/null && echo "note: emptied this container's /usr/include (as on SteamOS)"; fi
RUN="$APPDIR/AppRun"
[ "$(uname -m)" = aarch64 ] && ARM=1 || ARM=
LINK=$SA_HOME/appimage-tools
src=$SA_HOME/source
BUILD=$SA_HOME/release
T() { /usr/bin/time -f "%e s, peak %M kB" "$@" 2>&1; }   # not everywhere: falls back below
command -v /usr/bin/time >/dev/null 2>&1 || T() { "$@"; }

for step in "$@"; do
    case $step in
    tools)
        # nothing of these is installed in the container
        for t in clang gcc cc python3 cmake ninja make pkg-config glslangValidator; do
            command -v $t >/dev/null 2>&1 && echo "note: the container has $t"
        done
        "$RUN" --version >/work/version.txt 2>&1 || { cat /work/version.txt; fail "AppRun --version"; }
        pass "AppRun starts (VERSION $(cat /work/version.txt))"
        [ -L "$LINK" ] || fail "no link $LINK"
        pass "stable link $LINK -> $(readlink "$LINK")"
        for p in "llvm/bin/clang --version" "llvm/bin/ld.lld --version" "llvm/bin/llvm-ar --version" "cmake/bin/cmake --version" \
                 "ninja --version" "bin/make --version" "bin/pkgconf --version" "bin/nasm --version" "python/bin/python3 -I -c print(1)" \
                 "bin/wayland-scanner --version"; do
            [ -n "$ARM" ] && [ "${p%% *}" = bin/nasm ] && continue  # x86's assembler: not in the ARM64 image
            set -- $p
            exe=$LINK/$1; shift
            out=$(env -i PATH=/usr/bin:/bin "$exe" "$@" 2>&1 | head -1) || true
            [ -n "$out" ] || fail "$exe does not start"
            case $out in *"error while loading"*|*"not found"*) fail "$exe: $out" ;; esac
            pass "$exe: $out"
        done
        ;;
    deps)
        "$RUN" --check-deps | tee /work/deps.txt
        grep -q "all build dependencies found" /work/deps.txt || fail "--check-deps"
        pass "--check-deps: everything is there"
        "$RUN" doctor >/work/doctor.txt 2>&1; code=$?
        tail -25 /work/doctor.txt
        pass "doctor ran (exit $code)"
        ;;
    polluted)
        # what Steam does to a game: its own library path and a Python home that would break the bundled tools
        LD_LIBRARY_PATH=/nonexistent:/usr/lib PYTHONHOME=/nonexistent PYTHONPATH=/nonexistent LD_PRELOAD=/nonexistent/gameoverlayrenderer.so "$RUN" --check-deps >/work/polluted.txt 2>&1
        tail -1 /work/polluted.txt | grep -q "all build dependencies found" || fail "--check-deps with a polluted environment"
        # ld.so prints one error for every program it starts with a library that does not load: AppRun's own shell has that line, the tools must not
        n=$(grep -c "cannot be preloaded" /work/polluted.txt)
        [ "$n" -le 3 ] || fail "LD_PRELOAD reaches the tools ($n ld.so lines)"
        pass "--check-deps with LD_LIBRARY_PATH / LD_PRELOAD / PYTHONHOME / PYTHONPATH set to garbage"
        out=$(LD_LIBRARY_PATH=/nonexistent PYTHONHOME=/nonexistent "$RUN" --tool sa_paths.py --json | head -c 80)
        pass "a tool through AppRun: $out"
        ;;
    launcher)
        # the launcher is built by the bundled toolchain (the image can also carry one built the same way)
        start=$(date +%s)
        "$RUN" --build-launcher 2>&1 | tail -25
        L=$src/$APP_LAUNCHER
        [ -x "$L" ] || L=$(find "$SA_HOME/" -name "$APP_LAUNCHER" -type f | head -1)
        [ -x "$L" ] || fail "no launcher binary"
        pass "launcher built in $(( $(date +%s) - start )) s: $L ($(wc -c < "$L") bytes)"
        "$LINK/llvm/bin/llvm-readobj" --dynamic-table --needed-libs "$L" | grep -E 'RPATH|RUNPATH|NeededLibraries|^ *lib' | head -20
        if "$LINK/llvm/bin/llvm-readobj" --dynamic-table "$L" | grep -qE 'RPATH|RUNPATH'; then fail "the launcher has an RPATH/RUNPATH"; fi
        pass "no RPATH / RUNPATH in the launcher"
        grep -a -c -E "/app2?/|squashfs-root|\.mount_|appimage-tools" "$L" | sed 's/^/strings naming the image or the link: /'
        grep -a -q -E "/app/|\.mount_" "$L" && fail "the launcher names the image's path"
        pass "the launcher names no image path"
        # its libraries come from this computer (nothing of the image): which are missing in this bare container?
        env -i "$LINK/llvm/bin/llvm-readobj" --needed-libs "$L" | grep -E '^ *lib' | sed 's/^/needs: /'
        ;;
    loads)
        # the launcher binary starts: the shared libraries a Deck / desktop has (X11, Wayland, FreeType, fontconfig, D-Bus) are
        # installed into the container, as the computer would have them; the image brings none of them
        L=$src/$APP_LAUNCHER
        [ -x "$L" ] || fail "no launcher (run the launcher step first)"
        if command -v pacman >/dev/null 2>&1; then
            pacman -Sy --noconfirm libx11 libxcursor libxrandr libxkbcommon wayland freetype2 fontconfig dbus >/work/pkgs.log 2>&1 || { tail -5 /work/pkgs.log; fail "installing the runtime libraries"; }
        elif command -v apt-get >/dev/null 2>&1; then
            { apt-get update && apt-get install -y --no-install-recommends libx11-6 libxcursor1 libxrandr2 libxkbcommon0 libwayland-client0 \
                libwayland-cursor0 libfreetype6 libfontconfig1 libdbus-1-3 libvulkan1 mesa-vulkan-drivers; } >/work/pkgs.log 2>&1 || { tail -5 /work/pkgs.log; fail "installing the runtime libraries"; }
        fi
        missing=$(env -i "$LINK/llvm/bin/llvm-readobj" --needed-libs "$L" | grep -E '^ *lib' | sed 's/^ *//' | while read -r l; do
            [ -n "$(find /usr/lib /usr/lib64 /lib -name "$l" 2>/dev/null | head -1)" ] || echo "$l"; done)
        [ -z "$missing" ] || fail "libraries still missing: $missing"
        pass "every library the launcher links is on this computer"
        # what AppRun gives it: the bundled Python and tools first on PATH, the data home, nothing else
        out=$(timeout 600 env -i HOME=/work/home2 SA_HOME=$SA_HOME SA_BUNDLED_TOOLS=$LINK SA_CMAKE=$LINK/cmake/bin/cmake SA_NINJA=$LINK/ninja \
              PATH=$LINK/python/bin:$LINK/llvm/bin:$LINK/bin:$LINK/cmake/bin:/usr/bin:/bin "$L" --self-test 2>&1); code=$?
        echo "$out" | tail -25
        [ $code -eq 0 ] || fail "$APP_LAUNCHER --self-test exited $code"
        pass "$APP_LAUNCHER --self-test passed (repository, tools, disc check, the packaging guard, renderer and fonts offscreen)"
        ;;
    build)
        # CMake configure of the game's tree (with no generated code CMake configures the recompiler and analyzer only), then
        # real C++ files: the recompiler (PS2Recomp, fmt, libdwarf, rabbitizer ...) compiled and linked with the bundled toolchain
        start=$(date +%s)
        "$RUN" --tool build.py --target ps2_recomp 2>&1 | tail -30
        [ -f "$BUILD/build.ninja" ] || fail "configure of the game's tree: no build.ninja"
        pass "configure + ps2_recomp built in $(( $(date +%s) - start )) s"
        pass "$(find "$BUILD" -name '*.o' -o -name '*.obj' | wc -l) object files, $(find "$BUILD" -name '*.a' | wc -l) archives"
        exe=$(find "$BUILD" -name ps2xRecomp -type f | head -1)
        [ -x "$exe" ] || exe=$(find "$BUILD" -type f -perm -u+x -name 'ps2*' | head -1)
        pass "recompiler: $exe ($(wc -c < "$exe") bytes)"
        "$exe" --help 2>&1 | head -2
        if "$LINK/llvm/bin/llvm-readobj" --dynamic-table "$exe" | grep -qE 'RPATH|RUNPATH'; then fail "the recompiler has an RPATH/RUNPATH"; fi
        pass "no RPATH / RUNPATH in the recompiler"
        # one runtime file as well: the runtime is not in this tree without generated code, and a missing size_t in it was released
        cflags=$("$LINK/python/bin/python3" -I -c "import sys; sys.path.insert(0, '$src/tools'); import toolchain as tc; print(tc.bundled_flags('$LINK'))")
        rt="$src/third_party/PS2Recomp/ps2xRuntime"
        if [ -n "$ARM" ]; then neon=$(find "$src/deps" "$BUILD/_deps" -name sse2neon.h 2>/dev/null | head -1); set -- "-I$(dirname "$neon")"; else set -- -mavx2; fi
        # shellcheck disable=SC2086
        "$LINK/llvm/bin/clang++" $cflags -std=c++20 -fsyntax-only "$@" -I"$rt/include" -I"$rt/host_include" "$rt/src/lib/vu/ps2_vu1_fast.cpp" \
            || fail "ps2_vu1_fast.cpp does not compile with the bundled toolchain"
        pass "ps2_vu1_fast.cpp compiles"
        # no path of the image in anything the build wrote that stays: caches, ninja files, objects, the binary
        # (CMake's own log of the compiler checks, CMakeConfigureLog.yaml, quotes the real path and is never read again)
        # and CMake's unused C++ module scan rules (rules.ninja: a rule for clang-scan-deps, which is not in the image, with clang's
        # real resource dir; nothing runs it because the project has no C++ modules)
        bad=$(grep -rl -E "/app2?/|squashfs-root|\.mount_" "$BUILD" "$exe" 2>/dev/null | grep -v CMakeConfigureLog | grep -v 'rules.ninja$' | grep -v 'Compiler.cmake$' | head -5)
        # CMakeCXXCompiler.cmake records clang's resource dir (the real path of the mount), used only by that module scan
        for f in $(find "$BUILD/CMakeFiles" -name 'CMake*Compiler.cmake'); do
            grep -v CLANG_RESOURCE_DIR "$f" | grep -q -E "/app2?/|squashfs-root|\.mount_" && bad="$bad $f"
        done
        for f in $(find "$BUILD" -name rules.ninja); do
            grep -v CLANG_SCAN_DEPS "$f" | grep -q -E "/app2?/|squashfs-root|\.mount_" && bad="$bad $f"
        done
        [ -z "$bad" ] || { echo "$bad"; fail "build files name the image's path"; }
        pass "no build file names the image's path (CMakeCache, build.ninja, objects, the binary)"
        grep -E '^(CMAKE_COMMAND|CMAKE_CXX_COMPILER|CMAKE_SYSROOT|CMAKE_SKIP_RPATH|CMAKE_LINKER_TYPE)' "$BUILD/CMakeCache.txt"
        ;;
    shaders)
        # the project's HLSL compiled to SPIR-V by the glslang the build made from deps/ (the launcher's build did the same)
        g=$(find "$SA_HOME/build-tools" -name glslang -type f | head -1)
        [ -x "$g" ] || fail "no glslang built"
        for spec in "present.hlsl vs_main vert kPresentVS" "present.hlsl ps_main frag kPresentPS" "gs_draw.hlsl vs_world vert kGsWorldVS" "gs_draw.hlsl ps_main frag kGsDrawPS"; do
            set -- $spec
            "$LINK/python/bin/python3" -I "$src/tools/hlsl_spirv.py" --glslang "$g" --stage $3 --entry $2 --name ${4}_spv \
                --out /work/$4.h -D DUAL_SOURCE=0 -D SAMPLE_MODE=0 "$src/src/render/shaders/$1" || fail "shader $1 $2"
            pass "shader $1 $2: $(wc -c < /work/$4.h) bytes of SPIR-V header"
        done
        ;;
    sdl)
        # SDL3 (the project's own copy in deps/) built with the bundled toolchain and ThinLTO, then a small SDL3 + Vulkan program
        # linked with ThinLTO against it
        start=$(date +%s)
        # the defines come from tools/toolchain.py as a list (one of them holds spaces), so Python starts CMake
        "$LINK/python/bin/python3" -I - "$LINK" "$src" > /work/sdl-configure.log 2>&1 <<'EOP' || { tail -30 /work/sdl-configure.log; fail "SDL3 configure"; }
import os, subprocess, sys
link, src = sys.argv[1:3]
sys.path.insert(0, os.path.join(src, "tools"))
import toolchain as tc
cmd = [link + "/cmake/bin/cmake", "-G", "Ninja", "-S", src + "/deps/SDL3", "-B", "/work/sdl-build", "-DCMAKE_MAKE_PROGRAM=" + link + "/ninja"]
cmd += tc.bundled_defines(link)
cmd += ["-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_C_FLAGS_RELEASE=-O2 -flto=thin", "-DSDL_STATIC=ON", "-DSDL_SHARED=OFF", "-DSDL_TESTS=OFF",
        "-DSDL_EXAMPLES=OFF", "-DSDL_INSTALL=OFF", "-DSDL_X11_XTEST=OFF"]
env = tc.bundled_env(dict(os.environ), link)
sys.exit(subprocess.call(cmd, env=env))
EOP
        grep -E -i 'wayland|x11|vulkan' /work/sdl-configure.log | head -8
        "$LINK/ninja" -C /work/sdl-build > /work/sdl-build.log 2>&1 || { tail -30 /work/sdl-build.log; fail "SDL3 build"; }
        pass "SDL3 configured and built with ThinLTO in $(( $(date +%s) - start )) s"
        lib=/work/sdl-build/libSDL3.a
        inc="$src/deps/SDL3/include"; vk="$src/deps/VulkanHeaders/include"
        cat > /work/sdlvk.c <<'EOC'
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <vulkan/vulkan.h>
#include <stdio.h>
int main(void) {
    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
    (void)app;
    printf("SDL %d, Vulkan header %d\n", SDL_GetVersion(), VK_HEADER_VERSION);
    return 0;
}
EOC
        cflags=$("$LINK/python/bin/python3" -I -c "import sys; sys.path.insert(0, '$src/tools'); import toolchain as tc; print(tc.bundled_flags('$LINK'))")
        # shellcheck disable=SC2086
        "$LINK/llvm/bin/clang" $cflags -O2 -flto=thin -fuse-ld=lld -I"$inc" -I"$vk" /work/sdlvk.c "$lib" -ldl -lm -lpthread -o /work/sdlvk \
            || fail "SDL3 + Vulkan link"
        "$LINK/llvm/bin/llvm-readobj" --file-headers /work/sdlvk | grep -E 'Machine|Type'
        "$LINK/llvm/bin/llvm-readobj" --needed-libs /work/sdlvk | grep -E '^ *lib' | sed 's/^/needs: /'
        /work/sdlvk
        pass "SDL3 + Vulkan program linked with ThinLTO and ran"
        ;;
    ffmpeg)
        # the movies' FFmpeg: the recipe of third_party/PS2Recomp/ps2xRuntime/CMakeLists.txt (SA_FFMPEG=bundled) by hand with the
        # image's make, nasm and clang: MPEG-2 decoder + swscale, static
        mkdir -p /work/ffmpeg && cd /work/ffmpeg || fail "no /work"
        [ -d src ] || { "$LINK/cmake/bin/cmake" -E tar xJf "$src/deps/ffmpeg-7.1.2.tar.xz" && mv ffmpeg-7.1.2 src; } || fail "unpacking FFmpeg"
        cflags=$("$LINK/python/bin/python3" -I -c "import sys; sys.path.insert(0, '$src/tools'); import toolchain as tc; print(tc.bundled_flags('$LINK'))")
        start=$(date +%s)
        mkdir -p build && cd build
        if [ -n "$ARM" ]; then set -- --arch=aarch64; else set -- --arch=x86_64 --x86asmexe="$LINK/bin/nasm"; fi
        PATH=$LINK/bin:$LINK/llvm/bin:/usr/bin:/bin ../src/configure --prefix=/work/ffmpeg/install --cc="$LINK/llvm/bin/clang" \
            --ar="$LINK/llvm/bin/llvm-ar" --ranlib="$LINK/llvm/bin/llvm-ranlib" --nm="$LINK/llvm/bin/llvm-nm" --strip="$LINK/llvm/bin/llvm-strip" \
            "$@" --target-os=linux --enable-static --disable-shared --enable-pic \
            --disable-everything --enable-decoder=mpeg2video --enable-parser=mpegvideo --enable-swscale --disable-avformat \
            --disable-avdevice --disable-avfilter --disable-swresample --disable-programs --disable-doc --disable-network \
            --disable-autodetect --disable-debug "--extra-cflags=$cflags" "--extra-ldflags=$cflags -fuse-ld=lld" \
            "--host-cflags=$cflags" "--host-ldflags=$cflags -fuse-ld=lld" > /work/ffmpeg/configure.log 2>&1 \
            || { tail -20 /work/ffmpeg/configure.log; fail "FFmpeg configure"; }
        PATH=$LINK/bin:$LINK/llvm/bin:/usr/bin:/bin "$LINK/bin/make" -j"$(nproc)" > /work/ffmpeg/make.log 2>&1 || { tail -20 /work/ffmpeg/make.log; fail "FFmpeg make"; }
        PATH=$LINK/bin:$LINK/llvm/bin:/usr/bin:/bin "$LINK/bin/make" install > /work/ffmpeg/install.log 2>&1 || fail "FFmpeg install"
        ls -la /work/ffmpeg/install/lib/*.a
        grep -E 'x86asm|nasm|ASM' /work/ffmpeg/configure.log | head -3
        grep -a -l -E "/app2?/|\.mount_" /work/ffmpeg/install/lib/*.a && fail "FFmpeg names the image's path"
        pass "FFmpeg 7.1.2 (MPEG-2 + swscale) built static with the image's make, nasm and clang in $(( $(date +%s) - start )) s; no image path in it"
        ;;
    game)
        # the game as a player builds it: the disc is translated (recompiler), then the whole game compiled and linked, with only
        # the tools of the image (the container has no compiler); /iso/sa.iso is the disc, mounted read-only
        [ -f /iso/sa.iso ] || fail "no /iso/sa.iso (appimage_check.py --iso DISC)"
        start=$(date +%s)
        "$RUN" --tool build.py --recompile /iso/sa.iso ${SA_CHECK_BUILD_ARGS:-} > /work/game-build.log 2>&1; code=$?
        tail -40 /work/game-build.log
        [ $code -eq 0 ] || fail "the game build exited $code"
        exe=$(find "$SA_HOME/" -maxdepth 3 -name sa -type f | head -1)
        [ -x "$exe" ] || fail "no game binary"
        pass "the game built from the disc in $(( ($(date +%s) - start) / 60 )) min: $exe ($(wc -c < "$exe") bytes)"
        ;;
    run)
        # starts what was built, in a Debian container with the libraries a computer has, a virtual X display and the software Vulkan
        # (lavapipe): the launcher's pictures, then the game hidden from the test save "outside" (docs/LINUX.md "AppImage"); the proof is
        # "[mapsave] SAVE LOADED" in the game's log. /iso/sa.iso (disc) and /saves (the private test saves) are mounted read-only.
        L=$src/$APP_LAUNCHER; exe=$SA_HOME/build/sa
        [ -x "$exe" ] || exe=$(find "$SA_HOME/" -maxdepth 3 -name sa -type f | head -1)
        [ -x "$exe" ] || fail "no game binary (run the game step first)"
        { apt-get update && apt-get install -y --no-install-recommends xvfb xauth libvulkan1 mesa-vulkan-drivers libx11-6 libxcursor1 libxrandr2 \
            libxkbcommon0 libwayland-client0 libwayland-cursor0 libfreetype6 libfontconfig1 libdbus-1-3 libasound2 libxext6 libxi6 libxfixes3 \
            libxss1 libxrender1 libdrm2 libgbm1 libudev1 libxcb1 fonts-dejavu-core; } >/work/pkgs-run.log 2>&1 || { tail -5 /work/pkgs-run.log; fail "installing the runtime libraries"; }
        Xvfb :99 -screen 0 1280x720x24 >/work/xvfb.log 2>&1 &
        sleep 3
        export DISPLAY=:99 XDG_RUNTIME_DIR=/tmp/xdg; mkdir -p /tmp/xdg; chmod 700 /tmp/xdg
        PYENV="env -i PS2X_NO_SLOT=1 SA_NO_SLOT=1 HOME=/work/home2 DISPLAY=:99 XDG_RUNTIME_DIR=/tmp/xdg SA_HOME=$SA_HOME PATH=$LINK/python/bin:/usr/bin:/bin"
        $PYENV "$L" --self-test 2>&1 | tail -8; $PYENV "$L" --self-test >/dev/null 2>&1 || fail "launcher --self-test"
        pass "launcher --self-test"
        # the launcher's pictures (offscreen, software Vulkan), the checks of tools/launcher_render_check.py
        $PYENV "$LINK/python/bin/python3" -I "$src/tools/launcher_render_check.py" "$L" --skip-compile >/work/render.log 2>&1; code=$?
        tail -15 /work/render.log
        [ $code -eq 0 ] || fail "launcher_render_check.py (exit $code)"
        pass "launcher pictures (launcher_render_check.py offscreen part)"
        mkdir -p "$src/internal/test-saves" && cp -r /saves/outside "$src/internal/test-saves/" || fail "no /saves/outside"
        mkdir -p /work/rundata
        cat > /work/rungame.py <<'EOP'
import os, sys, time
src, exe = sys.argv[1:3]
sys.path.insert(0, os.path.join(src, "tools"))
import gamectl
limit = float(os.environ.get("SA_RUN_LIMIT", "5400"))
g = gamectl.HiddenGame(exe, "/iso/sa.iso", "/work/rundata", 47311, save="outside", timeout=limit, keep=True, prefix="rungame_",
                       env={"PS2X_HIDDEN_WINDOW": "1280x720"})
print("game started, scratch", g.work, flush=True)
t0 = time.time()
ok = g.wait(limit)
print("control channel up: %s after %d s" % (ok, time.time() - t0), flush=True)
if ok:
    loaded = g.load_save(limit=limit)
    print("load_save returned %s after %d s" % (loaded, time.time() - t0), flush=True)
    try:
        print(g.send("ctx", 120.0), flush=True)
        print(g.send("trainer status", 120.0), flush=True)
    except Exception as e:
        print("channel: %r" % (e,), flush=True)
log = open(g.log_path, errors="replace").read()
print("[mapsave] lines:", [l for l in log.splitlines() if "[mapsave]" in l][:6], flush=True)
open("/work/game-run.log", "w").write(log[-200000:])
g.stop()
sys.exit(0 if "SAVE LOADED" in log else 3)
EOP
        timeout 7000 $PYENV "$LINK/python/bin/python3" -I /work/rungame.py "$src" "$exe"; code=$?
        grep -a -c "SAVE LOADED" /work/game-run.log | sed 's/^/SAVE LOADED lines in the log: /'
        [ $code -eq 0 ] || fail "the game did not report [mapsave] SAVE LOADED (exit $code; /work/game-run.log)"
        pass "the game ran hidden (software Vulkan, virtual display) from the test save and logged [mapsave] SAVE LOADED"
        ;;
    move)
        # the same files under another path (RecompLauncher unpacks to a new folder, the AppImage mounts at a new place)
        [ -d /app2 ] || fail "no /app2 (the driver mounts the image a second time there)"
        APPDIR=/app2 /app2/AppRun --check-deps | tail -1 | grep -q "all build dependencies found" || fail "--check-deps from /app2"
        [ "$(readlink "$LINK")" = "/app2/usr/lib/sa-tools" ] || fail "the link names $(readlink "$LINK")"
        pass "AppRun from /app2: the link now names $(readlink "$LINK")"
        # a real run, not -n: ninja's dry run always shows CMake's glob re-check as "Re-running CMake"
        env -i PATH=/usr/bin:/bin "$LINK/ninja" -C "$BUILD" ps2_recomp 2>&1 | tail -4 | tee /work/ninja_n.txt
        grep -q "no work to do" /work/ninja_n.txt || fail "ninja rebuilds something after the move"
        pass "ninja: no work to do after the move (the build tree only knows the link: nothing was rebuilt)"
        ;;
    esac
done
