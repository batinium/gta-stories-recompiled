# GTA Stories (PS2: Vice City Stories and Liberty City Stories) on the shared recompiler, runtime and renderer. Included by the
# top CMakeLists.txt with SA_GAME=stories (games/stories/tools/build.py passes it, with VCS_GAME and SA_GENERATED_DIR), built
# into build/stories/ and build/stories/lcs/.
#
# Shared: third_party/PS2Recomp, src/platform, src/rhi, src/render and recomp_core (src/core, src/ui, src/settings, src/util, src/debug,
# src/disc: the menus, the settings, the trainer's window, the recorder, the captures); on phones src/android and src/ios. Its game code is in vcs/, lcs/ and common/
# (the shared menus' side of it: common/stories_*.cpp), main.cpp and res/ here. Still Stories' own copies until their stages
# (docs/SHARED_CODE.md "Parked paths"): src/sound, launcher/ and the one-process Windows host in host/.
set(STORIES_DIR "${CMAKE_CURRENT_LIST_DIR}")

# The PS2's 32 MB, as Stories' hooks and heaps expect (the runtime's default is a 256 MB address space for San Andreas' bigger heap)
add_compile_definitions(PS2X_EE_RAM_MB=32)

# The code includes "game/<file>" and "stories/<file>": links in the build tree (stories_include/) give those names.
set(STORIES_INCLUDE_DIR "${CMAKE_BINARY_DIR}/stories_include")
foreach(_stories_link game:vcs game:lcs game:common stories:host)
    string(REPLACE ":" ";" _stories_link "${_stories_link}")
    list(GET _stories_link 0 _stories_name)
    list(GET _stories_link 1 _stories_dir)
    file(GLOB _stories_files LIST_DIRECTORIES false "${STORIES_DIR}/${_stories_dir}/*")
    file(MAKE_DIRECTORY "${STORIES_INCLUDE_DIR}/${_stories_name}")
    foreach(_f ${_stories_files})
        get_filename_component(_n "${_f}" NAME)
        file(CREATE_LINK "${_f}" "${STORIES_INCLUDE_DIR}/${_stories_name}/${_n}" SYMBOLIC COPY_ON_ERROR)
    endforeach()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${STORIES_DIR}/${_stories_dir}")
endforeach()

# The game the generated code is from: vcs, or lcs for Liberty City Stories (tools/build.py --game lcs: its own build folder and
# generated code; main.cpp boots its ELF and none of VCS's game code runs)
set(VCS_GAME "vcs" CACHE STRING "The game: vcs, or lcs")
set_property(CACHE VCS_GAME PROPERTY STRINGS vcs lcs)
get_filename_component(VCS_GENERATED_ROOT "${SA_GENERATED_DIR}" DIRECTORY)
include("${CMAKE_SOURCE_DIR}/src/util/win_utf8.cmake")
include("${CMAKE_SOURCE_DIR}/src/core/core.cmake") # RECOMP_CORE_SOURCES: the shared code, recomp_core_finish()
# The recompiler's libdwarf without zlib / zstd (a PS2 ELF has no compressed debug sections): with them it links the build
# PC's own, a DLL the player's Windows may not find (0xC0000135). Set here and not in ps2xRecomp, whose files decide
# whether San Andreas' converted code is current: a change there would ask every player to convert again
set(ENABLE_DECOMPRESSION OFF CACHE BOOL "" FORCE)

# [android] [ios] The phones: the app is the runtime and our code, built without any game code, and each city's generated code is a
# library of its own that the app loads at the start (docs/ANDROID.md, docs/IOS.md "One app, two games"): the target ps2GameLibrary.
#   Android: tools/android.py configures a build without generated code for the app and one with it for each city's pack
#   VCS_IOS_GAME_LIBRARY   iOS: also build that library, from the generated code
option(VCS_IOS_GAME_LIBRARY "iOS: build the game pack library librecomp_game_<game>.dylib from the generated code" OFF)
set(STORIES_SPLIT OFF)
if(IOS OR (ANDROID AND SA_SPLIT))
    set(STORIES_SPLIT ON)
endif()
if(IOS)
    include("${STORIES_DIR}/src/ios/game_abi.cmake")
endif()
if((VCS_IOS_GAME_LIBRARY OR (ANDROID AND NOT STORIES_SPLIT)) AND NOT SA_HAVE_GENERATED)
    message(FATAL_ERROR "This build needs the generated code, and ${SA_GENERATED_DIR} has none (games/stories/tools/build.py --recompile <your iso>)")
endif()
set(PS2X_BUILD_RUNTIME ON CACHE BOOL "" FORCE)
set(PS2X_SPLIT_RUNTIME ${STORIES_SPLIT} CACHE BOOL "" FORCE)
if(NOT SA_HAVE_GENERATED AND NOT STORIES_SPLIT)
    message(STATUS "No generated code in ${SA_GENERATED_DIR}: the recompiler only (games/stories/tools/build.py --recompile)")
    set(PS2X_BUILD_RUNTIME OFF CACHE BOOL "" FORCE)
    add_subdirectory(third_party/PS2Recomp)
    sa_windows_utf8(ps2_recomp)
    sa_windows_utf8(ps2_analyzer)
    return()
endif()

# [stories] Both cities in one process (docs/STORIES.md "One process"; Windows only, opt-in): the game as a DLL
# (<game>_game.dll, entry host/game_dll.cpp) instead of <game>.exe, for the host stories.exe (host/host.cpp, built
# in the same tree). Off: nothing changes.
option(VCS_GAME_DLL "Windows: build the game as <game>_game.dll for the one-process host stories.exe" OFF)
if(VCS_GAME_DLL AND NOT WIN32)
    message(FATAL_ERROR "VCS_GAME_DLL is for Windows desktop builds")
endif()
if(VCS_GAME_DLL) # the shared src/platform has no window inside another program's yet: each city would open its own
    message(FATAL_ERROR "VCS_GAME_DLL: the shared src/platform cannot put the window into the host's yet (host/stories_child.h)")
endif()
set(PS2X_RUNNER_SHARED ${VCS_GAME_DLL} CACHE BOOL "" FORCE)

file(GLOB_RECURSE VCS_SOURCES CONFIGURE_DEPENDS
    "${STORIES_DIR}/src/*.cpp" "${STORIES_DIR}/vcs/*.cpp" "${STORIES_DIR}/lcs/*.cpp" "${STORIES_DIR}/common/*.cpp")
list(FILTER VCS_SOURCES EXCLUDE REGEX "/stories/src/(android|ios)/") # the phone builds' pieces
# VU1 microprograms compiled to C++ by tools/vu1_recomp.py (from the user's ELF; vcs/data/vu1_uploads.txt), next to the EE code:
# the tables are vu1_compiled.cpp, the code is in vu1_compiled_partNN.cpp
file(GLOB _vcs_vu1 CONFIGURE_DEPENDS "${VCS_GENERATED_ROOT}/vu1/*.cpp")
if(NOT STORIES_SPLIT)
    list(APPEND VCS_SOURCES ${_vcs_vu1})
endif()

add_subdirectory(src/platform)
add_subdirectory(src/rhi)
add_subdirectory(src/render)
add_library(sa_host INTERFACE)
target_link_libraries(sa_host INTERFACE sa_platform sa_render)
set(PS2X_HOST_PLATFORM_TARGET sa_host CACHE STRING "" FORCE)
set(PS2X_PARALLEL_GS_DIR "${CMAKE_SOURCE_DIR}/third_party/parallel-gs" CACHE PATH "" FORCE)
set(_stories_library_sources "")
if(STORIES_SPLIT)
    set(_stories_no_generated "${CMAKE_BINARY_DIR}/vcs_no_generated") # an empty folder: nothing to glob, no header
    file(MAKE_DIRECTORY "${_stories_no_generated}")
    set(PS2X_RUNNER_SOURCE_DIR "${_stories_no_generated}" CACHE PATH "" FORCE)
    if(VCS_IOS_GAME_LIBRARY OR (ANDROID AND SA_HAVE_GENERATED))
        file(GLOB _stories_library_sources CONFIGURE_DEPENDS "${SA_GENERATED_DIR}/*.cpp")
        list(APPEND _stories_library_sources ${_vcs_vu1})
        if(IOS) # the stamp is a symbol there (Mach-O has no ELF section to read from the file)
            set(_stories_stamp "${CMAKE_SOURCE_DIR}/src/ios/game_pack_stamp.cpp")
        else()
            set(_stories_stamp "${STORIES_DIR}/src/android/pack_entry.cpp") # android.cmake gives it its values
        endif()
        list(APPEND _stories_library_sources "${_stories_stamp}")
    endif()
else()
    set(PS2X_RUNNER_SOURCE_DIR "${SA_GENERATED_DIR}" CACHE PATH "" FORCE)
endif()
set(PS2X_GAME_LIBRARY_SOURCES "${_stories_library_sources}" CACHE STRING "" FORCE)
set(PS2X_GAME_LIBRARY_SOURCE_DIR "${SA_GENERATED_DIR}" CACHE PATH "" FORCE)
set(PS2X_RUNNER_EXTRA_SOURCES "${VCS_SOURCES}" CACHE STRING "" FORCE)
set(PS2X_RUNNER_CORE_SOURCES "${RECOMP_CORE_SOURCES}" CACHE STRING "" FORCE)
set(PS2X_RUNNER_MAIN "${STORIES_DIR}/main.cpp" CACHE FILEPATH "" FORCE)
set(PS2X_RUNNER_PCH_LAST "" CACHE INTERNAL "")
add_subdirectory(third_party/PS2Recomp)
recomp_core_finish() # its include folders
sa_windows_utf8(ps2_recomp)
sa_windows_utf8(ps2_analyzer)

set(SA_GAME_DIR "" CACHE PATH "Where the program goes (tools/toolchain.py passes it)")
set_target_properties(ps2EntryRunner PROPERTIES OUTPUT_NAME "${VCS_GAME}")
# [stories] the game as a DLL (VCS_GAME_DLL): main.cpp's main renamed, game_dll.cpp's entry exported,
# every getenv / _putenv_s of the DLL through game_dll.cpp's per-game environment overlay; and the host exe
if(VCS_GAME_DLL)
    set_target_properties(ps2EntryRunner PROPERTIES OUTPUT_NAME "${VCS_GAME}_game" PREFIX "")
    target_sources(ps2EntryRunner PRIVATE "${STORIES_DIR}/host/game_dll.cpp")
    set_property(SOURCE "${STORIES_DIR}/main.cpp" TARGET_DIRECTORY ps2EntryRunner
                 APPEND PROPERTY COMPILE_DEFINITIONS "main=vcs_game_main")
    set_source_files_properties("${STORIES_DIR}/host/game_dll.cpp" TARGET_DIRECTORY ps2EntryRunner
                                PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON SKIP_PRECOMPILE_HEADERS ON)
    target_compile_definitions(ps2EntryRunner PRIVATE VCS_GAME_DLL=1)
    target_link_options(ps2EntryRunner PRIVATE "-Wl,--wrap=getenv" "-Wl,--wrap=_putenv_s" "-Wl,--wrap=_Exit"
                       "-Wl,--wrap=__stdio_common_vfprintf" "-Wl,--wrap=fwrite" "-Wl,--wrap=fputs" "-Wl,--wrap=puts"
                       "-Wl,--wrap=fputc")
    add_executable(stories WIN32 "${STORIES_DIR}/host/host.cpp")
    target_compile_definitions(stories PRIVATE UNICODE _UNICODE)
    target_link_options(stories PRIVATE -municode)
    target_link_libraries(stories PRIVATE shell32)
    if(SA_GAME_DIR)
        set_target_properties(stories PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${SA_GAME_DIR}")
    endif()
endif()
if(SA_GAME_DIR)
    set_target_properties(ps2EntryRunner PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${SA_GAME_DIR}")
endif()
# Stories' own src/ before the shared one: src/sound has the same names there
target_include_directories(ps2EntryRunner BEFORE PRIVATE "${STORIES_DIR}/src" "${STORIES_INCLUDE_DIR}" "${STORIES_INCLUDE_DIR}/game")
target_include_directories(ps2EntryRunner PRIVATE "${CMAKE_SOURCE_DIR}/src"
                           "${CMAKE_SOURCE_DIR}/third_party/PS2Recomp/ps2xRuntime/host_include")
target_link_libraries(ps2EntryRunner PRIVATE sa_host)
if(APPLE AND NOT IOS) # the system's video and sound encoders; elsewhere an installed ffmpeg
    target_sources(ps2EntryRunner PRIVATE "${CMAKE_SOURCE_DIR}/src/core/capture/record_apple.mm")
    set_source_files_properties("${CMAKE_SOURCE_DIR}/src/core/capture/record_apple.mm" TARGET_DIRECTORY ps2EntryRunner PROPERTIES
        COMPILE_OPTIONS "-fobjc-arc" SKIP_UNITY_BUILD_INCLUSION ON SKIP_PRECOMPILE_HEADERS ON)
    target_link_libraries(ps2EntryRunner PRIVATE "-framework AVFoundation" "-framework CoreMedia" "-framework CoreVideo"
                          "-framework Accelerate" "-framework Foundation")
endif()
if(ANDROID)
    include("${STORIES_DIR}/src/android/android.cmake")
elseif(IOS)
    include("${STORIES_DIR}/src/ios/ios.cmake")
endif()
if(TARGET ps2GameLibrary)
    target_include_directories(ps2GameLibrary PRIVATE "${STORIES_DIR}/src" "${CMAKE_SOURCE_DIR}/src")
endif()
# another game's bring-up (VCS_GAME): main.cpp boots its ELF
if(NOT VCS_GAME STREQUAL "vcs")
    string(TOUPPER "${VCS_GAME}" _vcs_game_upper)
    set_property(SOURCE "${STORIES_DIR}/main.cpp" TARGET_DIRECTORY ps2EntryRunner
                 APPEND PROPERTY COMPILE_DEFINITIONS "VCS_GAME_${_vcs_game_upper}=1")
    # VCS's hooks still compile (they never run): their calls to VCS's generated functions go by address
    # (game/game_functions.h) - another game's code has none of those names
    set_property(SOURCE ${VCS_SOURCES} "${STORIES_DIR}/main.cpp" TARGET_DIRECTORY ps2EntryRunner
                 APPEND PROPERTY COMPILE_DEFINITIONS "VCS_GAME_OTHER=1")
endif()
# Windows: our manifest in place of the linker's, for the UTF-8 code page (non-ASCII folders; res/vcs.manifest)
# ... and the exe's icon and version information (res/vcs.rc): games/stories/VERSION, as a header only
# the resource file sees - a compile definition would rebuild every generated file at each new version
if(WIN32)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${STORIES_DIR}/VERSION")
    file(STRINGS "${STORIES_DIR}/VERSION" VCS_VERSION LIMIT_COUNT 1)
    string(REGEX MATCH "^([0-9]+)\\.([0-9]+)\\.([0-9]+)" _vcs_version_numbers "${VCS_VERSION}")
    if(NOT _vcs_version_numbers)
        message(FATAL_ERROR "VERSION must start with major.minor.patch (it holds '${VCS_VERSION}')")
    endif()
    file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/vcs_version/vcs_version.h" CONTENT "#define VCS_VERSION_MAJOR ${CMAKE_MATCH_1}
#define VCS_VERSION_MINOR ${CMAKE_MATCH_2}
#define VCS_VERSION_PATCH ${CMAKE_MATCH_3}
#define VCS_VERSION_TEXT \"${VCS_VERSION}\"
")
    target_sources(ps2EntryRunner PRIVATE "${STORIES_DIR}/res/vcs.rc")
    # the resource compiler doesn't report the files it embeds
    set_source_files_properties("${STORIES_DIR}/res/vcs.rc" TARGET_DIRECTORY ps2EntryRunner
        PROPERTIES OBJECT_DEPENDS "${STORIES_DIR}/res/vcs.manifest;${STORIES_DIR}/res/vcs.ico;${STORIES_DIR}/res/lcs.ico;${CMAKE_BINARY_DIR}/vcs_version/vcs_version.h"
                   INCLUDE_DIRECTORIES "${CMAKE_BINARY_DIR}/vcs_version")
    # [lcs] the icon and file names by game: lcs.exe gets res/lcs.ico (vcs.rc)
    if(VCS_GAME STREQUAL "lcs")
        set_property(SOURCE "${STORIES_DIR}/res/vcs.rc" TARGET_DIRECTORY ps2EntryRunner
                     APPEND PROPERTY COMPILE_DEFINITIONS "VCS_GAME_LCS=1")
    endif()
    if(MSVC)
        target_link_options(ps2EntryRunner PRIVATE /MANIFEST:NO)  # lld in mingw mode makes none of its own
    endif()
endif()
file(GLOB _vcs_register CONFIGURE_DEPENDS "${SA_GENERATED_DIR}/register_functions*.cpp")
set_source_files_properties(${_vcs_register} TARGET_DIRECTORY ps2EntryRunner PROPERTIES SKIP_UNITY_BUILD_INCLUSION TRUE)
# Our own sources aren't generated code; keep them out of the unity batches.
set_source_files_properties(${VCS_SOURCES} "${STORIES_DIR}/main.cpp" TARGET_DIRECTORY ps2EntryRunner
    PROPERTIES SKIP_UNITY_BUILD_INCLUSION TRUE SKIP_PRECOMPILE_HEADERS TRUE)

# Debug symbols for the runtime and our code (not the 240 MB of generated code),
# so the sampling profiler and debuggers can name host functions.
option(VCS_RUNTIME_DEBUG_INFO "Emit CodeView debug info for runtime + launcher" ON)
if(VCS_RUNTIME_DEBUG_INFO AND MSVC)
    foreach(t ps2_runtime ps2_iop)
        if(TARGET ${t})
            target_compile_options(${t} PRIVATE /Z7)
        endif()
    endforeach()
    set_source_files_properties(${VCS_SOURCES} ${RECOMP_CORE_SOURCES} "${STORIES_DIR}/main.cpp"
        TARGET_DIRECTORY ps2EntryRunner PROPERTIES COMPILE_OPTIONS "/Z7")
    target_link_options(ps2EntryRunner PRIVATE /DEBUG)
    target_link_libraries(ps2EntryRunner PRIVATE dbghelp)
elseif(VCS_RUNTIME_DEBUG_INFO AND MINGW)
    # llvm-mingw: CodeView in a PDB, as clang-cl's /Z7 /DEBUG - dbghelp (src/debug: crash handler, profiler) and
    # tools/minidbg.py read it the same way
    foreach(t ps2_runtime ps2_iop)
        if(TARGET ${t})
            target_compile_options(${t} PRIVATE -g -gcodeview)
        endif()
    endforeach()
    set_source_files_properties(${VCS_SOURCES} ${RECOMP_CORE_SOURCES} "${STORIES_DIR}/main.cpp"
        TARGET_DIRECTORY ps2EntryRunner PROPERTIES COMPILE_OPTIONS "-g;-gcodeview")
    target_link_options(ps2EntryRunner PRIVATE -g -Wl,--pdb=)
    target_link_libraries(ps2EntryRunner PRIVATE dbghelp)
elseif(VCS_RUNTIME_DEBUG_INFO)
    # Linux: line tables for the crash handler / profiler (src/debug, symbolized with llvm-symbolizer); frame pointers
    # for their backtraces
    foreach(t ps2_runtime ps2_iop)
        if(TARGET ${t})
            target_compile_options(${t} PRIVATE -gline-tables-only -fno-omit-frame-pointer)
        endif()
    endforeach()
    set_source_files_properties(${VCS_SOURCES} ${RECOMP_CORE_SOURCES} "${STORIES_DIR}/main.cpp"
        TARGET_DIRECTORY ps2EntryRunner PROPERTIES COMPILE_OPTIONS "-gline-tables-only;-fno-omit-frame-pointer")
    target_link_options(ps2EntryRunner PRIVATE -rdynamic)
endif()
# llvm-mingw: the profiler's __try / __except (src/debug/profiler.cpp) need the Microsoft extensions clang-cl has on
# (here, after the debug info's COMPILE_OPTIONS above, which would replace them)
if(MINGW)
    set_property(SOURCE "${CMAKE_SOURCE_DIR}/src/debug/profiler.cpp" TARGET_DIRECTORY ps2EntryRunner APPEND PROPERTY
                 COMPILE_OPTIONS -fms-extensions)
endif()
