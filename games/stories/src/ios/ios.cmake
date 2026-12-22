# [ios] Stories' iOS app (games/stories/docs/IOS.md): the shared bundle (src/ios/app.cmake) without game code, and in a tree of its own per
# game (VCS_IOS_GAME_LIBRARY) that game's code as a pack library. ../../tools/ios.py configures both. Included by ../../game.cmake.
set(SA_IOS_EXECUTABLE "GTAStoriesRecompiled")
set(SA_IOS_BUNDLE_ID "io.github.batinium.gtastories" CACHE STRING "iOS: the app's bundle identifier (tools/ios.py sets one of your team's)")
set(SA_IOS_DISPLAY_NAME "GTA Stories Recomp" CACHE STRING "iOS: the name under the icon")
set(SA_IOS_VERSION_FILE "${STORIES_DIR}/VERSION")
set(SA_IOS_MAIN "${STORIES_DIR}/main.cpp")
set(SA_IOS_MAIN_NAME "vcs_game_main")
set(SA_IOS_PLIST_EXTRA "")
# Split View / Stage Manager resize the app live: untried with these games, so the app has the whole screen
option(SA_IOS_MULTITASKING "iOS: take part in iPad multitasking (the app is resized live)" OFF)
set(RECOMP_PACK_ABI "${VCS_GAME_ABI}")
set(RECOMP_PACK_HEADERS "${VCS_GAME_HEADERS_HASH}")
set(RECOMP_PACK_GAMES vcs lcs)
target_compile_definitions(ps2EntryRunner PRIVATE SA_IOS_FOLDER="GTAStoriesRecomp") # saves and the discs' bookmarks: as in every version
include("${CMAKE_SOURCE_DIR}/src/ios/app.cmake")

# the shared launcher's care for SDL's view and window (its size on an iPad, its end before the game's window)
set(_stories_ios_sources "${STORIES_DIR}/src/ios/ios_main.mm" "${STORIES_DIR}/src/ios/ios_launcher.mm"
    "${CMAKE_SOURCE_DIR}/launcher/platform/platform_sdl3_uikit.mm")
target_sources(ps2EntryRunner PRIVATE ${_stories_ios_sources})
set_source_files_properties(${_stories_ios_sources} TARGET_DIRECTORY ps2EntryRunner PROPERTIES
                            COMPILE_OPTIONS "-fobjc-arc" SKIP_UNITY_BUILD_INCLUSION ON SKIP_PRECOMPILE_HEADERS ON)
set_source_files_properties("${CMAKE_SOURCE_DIR}/launcher/platform/platform_sdl3_uikit.mm" TARGET_DIRECTORY ps2EntryRunner PROPERTIES
                            INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/launcher")
if(TARGET ps2GameLibrary)
    recomp_ios_pack_library("${VCS_GAME}")
endif()
message(STATUS "iOS: ${SA_IOS_PLATFORM} app ${SA_IOS_BUNDLE_ID} without game code, iOS ${SA_IOS_MIN_OS}+")
