# The code both games share (docs/SHARED_CODE.md), built once as the object library recomp_core: src/core, src/ui, src/settings,
# src/util, src/debug and src/disc. A game includes this file, hands RECOMP_CORE_SOURCES to the runtime before
# add_subdirectory(third_party/PS2Recomp) (PS2X_RUNNER_CORE_SOURCES: the library is made there, with the runner's flags, and linked
# into ps2EntryRunner) and calls recomp_core_finish() after it. Everything here must build and link in every game; nothing here
# names a game. San Andreas takes these files out of its own src/*.cpp list.
file(GLOB_RECURSE RECOMP_CORE_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/src/core/*.cpp"
    "${CMAKE_SOURCE_DIR}/src/ui/*.cpp"
    "${CMAKE_SOURCE_DIR}/src/settings/*.cpp"
    "${CMAKE_SOURCE_DIR}/src/util/*.cpp"
    "${CMAKE_SOURCE_DIR}/src/debug/*.cpp"
    "${CMAKE_SOURCE_DIR}/src/disc/*.cpp")
# The mod manager's files (src/core/mods: zlib, the .7z / .rar reader) and RetroAchievements (src/core/achievements: rcheevos, the
# token store's platform calls) are modules a game takes when it has those features; the launcher builds them for its pages. A game
# that wants one adds SA_CORE_MODS_SOURCES / SA_CORE_ACHIEVEMENTS_SOURCES to its own sources and links what the module needs (San
# Andreas' src/*.cpp list keeps both).
file(GLOB SA_CORE_MODS_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/core/mods/*.cpp")
file(GLOB SA_CORE_ACHIEVEMENTS_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/core/achievements/*.cpp")
# Script mods (src/core/scripts: Lua 5.0's compiler from third_party/lua50, the PC script loader's collections, its overlay drawing):
# a game whose scripts are Lua 5.0 adds SA_CORE_SCRIPTS_SOURCES to its sources with recomp_core_scripts_includes(). San Andreas leaves it out.
file(GLOB SA_CORE_SCRIPTS_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/core/scripts/*.cpp")
list(FILTER RECOMP_CORE_SOURCES EXCLUDE REGEX "/src/core/(mods|achievements|scripts)/")

# the include folder of Lua 5.0's sources for the script mods' module; after add_subdirectory(third_party/PS2Recomp)
function(recomp_core_scripts_includes)
    set_property(SOURCE ${SA_CORE_SCRIPTS_SOURCES} TARGET_DIRECTORY ps2EntryRunner APPEND PROPERTY
                 INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/third_party/lua50")
endfunction()

# RetroAchievements for a game with its own CMakeLists part (San Andreas' takes the files with its src/*.cpp): the module, rcheevos and
# what the token store needs. After add_subdirectory(third_party/PS2Recomp).
function(recomp_core_achievements)
    if(NOT TARGET sa_rcheevos)
        add_subdirectory("${CMAKE_SOURCE_DIR}/third_party/rcheevos" "${CMAKE_BINARY_DIR}/third_party/rcheevos")
    endif()
    target_sources(ps2EntryRunner PRIVATE ${SA_CORE_ACHIEVEMENTS_SOURCES})
    set_source_files_properties(${SA_CORE_ACHIEVEMENTS_SOURCES} TARGET_DIRECTORY ps2EntryRunner PROPERTIES
                                SKIP_UNITY_BUILD_INCLUSION ON SKIP_PRECOMPILE_HEADERS ON
                                INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/third_party/PS2Recomp/ps2xRuntime/host_include;$<TARGET_PROPERTY:sa_rcheevos,SA_HEADERS>")
    target_link_libraries(ps2EntryRunner PRIVATE sa_rcheevos)
    if(APPLE)
        target_link_libraries(ps2EntryRunner PRIVATE "-framework Security" "-framework CoreFoundation")
    elseif(WIN32)
        target_link_libraries(ps2EntryRunner PRIVATE crypt32)
    elseif(ANDROID)
        target_sources(ps2EntryRunner PRIVATE "${CMAKE_SOURCE_DIR}/src/android/https_android.cpp")
    endif()
endfunction()

# After add_subdirectory(third_party/PS2Recomp): the include folders of recomp_core (the runtime's own come with it). Nothing when the
# runtime is not built (no generated code: the recompiler only).
function(recomp_core_finish)
    if(TARGET recomp_core)
        target_include_directories(recomp_core PRIVATE "${CMAKE_SOURCE_DIR}/third_party/PS2Recomp/ps2xRuntime/host_include"
                                   "${CMAKE_SOURCE_DIR}/src")
        # libchdr (BSD-3-Clause): compressed disc images (.chd), read by src/disc/chd_reader.cpp alone, so only that file gets its headers
        # (the converted code's command stays as it is). An app's launcher may have added the library already.
        if(NOT TARGET sa_chdr)
            add_subdirectory("${CMAKE_SOURCE_DIR}/third_party/libchdr" "${CMAKE_BINARY_DIR}/third_party/libchdr")
        endif()
        target_link_libraries(recomp_core PUBLIC sa_chdr)
        set_property(SOURCE "${CMAKE_SOURCE_DIR}/src/disc/chd_reader.cpp" TARGET_DIRECTORY recomp_core APPEND PROPERTY
                     COMPILE_DEFINITIONS "SA_HAVE_CHD=1")
        set_property(SOURCE "${CMAKE_SOURCE_DIR}/src/disc/chd_reader.cpp" TARGET_DIRECTORY recomp_core APPEND PROPERTY
                     INCLUDE_DIRECTORIES "$<TARGET_PROPERTY:sa_chdr,SA_HEADERS>")
        if(WIN32) # src/debug: the crash handler and the profiler name host functions
            target_link_libraries(recomp_core PUBLIC dbghelp)
        endif()
        if(MINGW) # llvm-mingw: the profiler's __try / __except need the Microsoft extensions clang-cl has on. San Andreas' debug info
                  # replaces the COMPILE_OPTIONS later and adds this one again (the top CMakeLists.txt)
            set_property(SOURCE "${CMAKE_SOURCE_DIR}/src/debug/profiler.cpp" TARGET_DIRECTORY recomp_core APPEND PROPERTY
                         COMPILE_OPTIONS -fms-extensions)
        endif()
    endif()
endfunction()
