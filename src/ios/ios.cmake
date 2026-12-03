# [ios] The iOS app (docs/IOS.md): ps2EntryRunner as GTAStoriesRecompiled.app - the runtime, no game code - and, in a tree of its
# own per game (VCS_IOS_GAME_LIBRARY), that game's code as libvcs_game_<game>.dylib. Included from the top CMakeLists.txt
# inside its VCS_BUILD_GAME_RUNNER block. tools/ios.py configures both (CMAKE_SYSTEM_NAME=iOS, the device or the simulator
# SDK), puts the libraries into the bundle's Frameworks/ and signs everything afterwards with the user's own identity;
# nothing here knows a team or a certificate. Adapted from gta-sa-ps2-recomp's src/ios/ios.cmake (same author, GPL-3.0).
set(VCS_IOS_EXECUTABLE "GTAStoriesRecompiled")
set(VCS_IOS_BUNDLE_ID "io.github.batinium.gtastories" CACHE STRING "iOS: the app's bundle identifier (tools/ios.py sets one of your team's)")
set(VCS_IOS_DISPLAY_NAME "GTA Stories Recomp" CACHE STRING "iOS: the name under the icon")
file(STRINGS "${CMAKE_SOURCE_DIR}/VERSION" _vcs_ios_version LIMIT_COUNT 1)
string(REGEX MATCH "^[0-9]+(\\.[0-9]+)*" VCS_IOS_SHORT_VERSION "${_vcs_ios_version}")
if(NOT VCS_IOS_SHORT_VERSION)
    set(VCS_IOS_SHORT_VERSION "0.1")
endif()
if(CMAKE_OSX_SYSROOT MATCHES "[Ss]imulator")
    set(VCS_IOS_PLATFORM "iPhoneSimulator")
    set(VCS_IOS_PLATFORM_NAME "iphonesimulator")
else()
    set(VCS_IOS_PLATFORM "iPhoneOS")
    set(VCS_IOS_PLATFORM_NAME "iphoneos")
endif()
set(VCS_IOS_MIN_OS "${CMAKE_OSX_DEPLOYMENT_TARGET}")
if(NOT VCS_IOS_MIN_OS)
    set(VCS_IOS_MIN_OS "16.0")
endif()
# An iPad app that is not "requires full screen" shares the screen (Split View, Slide Over, Stage Manager) and is resized by
# the user at any moment. The game's window follows a resize (the renderer's swapchain), but it is untried on iOS here:
# full screen by default; -DVCS_IOS_MULTITASKING=ON to try.
option(VCS_IOS_MULTITASKING "iOS: take part in iPad multitasking (the app is resized live; untried)" OFF)
if(VCS_IOS_MULTITASKING)
    set(VCS_IOS_REQUIRES_FULLSCREEN "<false/>")
else()
    set(VCS_IOS_REQUIRES_FULLSCREEN "<true/>")
endif()
configure_file("${CMAKE_SOURCE_DIR}/src/ios/Info.plist.in" "${CMAKE_BINARY_DIR}/ios/Info.plist" @ONLY)

set(_vcs_ios_sources
    "${CMAKE_SOURCE_DIR}/src/ios/ios_main.mm"
    "${CMAKE_SOURCE_DIR}/src/ios/ios_app.mm"
    "${CMAKE_SOURCE_DIR}/src/ios/ios_env.mm"
    "${CMAKE_SOURCE_DIR}/src/ios/ios_launcher.mm"
    "${CMAKE_SOURCE_DIR}/src/ios/ios_game_library.cpp")
target_sources(ps2EntryRunner PRIVATE ${_vcs_ios_sources})
set_source_files_properties(${_vcs_ios_sources} TARGET_DIRECTORY ps2EntryRunner PROPERTIES
                            SKIP_UNITY_BUILD_INCLUSION ON SKIP_PRECOMPILE_HEADERS ON)
foreach(_f "ios_main.mm" "ios_app.mm" "ios_env.mm" "ios_launcher.mm")
    set_source_files_properties("${CMAKE_SOURCE_DIR}/src/ios/${_f}" TARGET_DIRECTORY ps2EntryRunner PROPERTIES
                                COMPILE_OPTIONS "-fobjc-arc")
endforeach()
# main.cpp's main is renamed (as on Android): src/ios/ios_main.mm is the entry point, SDL's UIKit app delegate calls it
set_source_files_properties("${CMAKE_SOURCE_DIR}/src/main.cpp" TARGET_DIRECTORY ps2EntryRunner PROPERTIES
                            COMPILE_DEFINITIONS "main=vcs_game_main" SKIP_UNITY_BUILD_INCLUSION ON)
set_target_properties(ps2EntryRunner PROPERTIES
    OUTPUT_NAME "${VCS_IOS_EXECUTABLE}"
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_BINARY_DIR}/ios/Info.plist"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app")
# SDL3 (static) brings its own frameworks; these are the app shell's (the disc picker, the launcher)
target_link_libraries(ps2EntryRunner PRIVATE SDL3::SDL3-static "-framework UIKit" "-framework Foundation"
                      "-framework UniformTypeIdentifiers" "-framework GameController" "-framework QuartzCore")
# the on-screen controls (docs/IOS.md "Touch controls"): a UIKit overlay (ios_touch.mm) and the game state it lays out by
# (ios_touch_state.cpp, plain C++). A block of its own, so a merge with changes to the list above stays trivial.
target_sources(ps2EntryRunner PRIVATE "${CMAKE_SOURCE_DIR}/src/ios/ios_touch.mm" "${CMAKE_SOURCE_DIR}/src/ios/ios_touch_state.cpp")
set_source_files_properties("${CMAKE_SOURCE_DIR}/src/ios/ios_touch.mm" TARGET_DIRECTORY ps2EntryRunner PROPERTIES
                            COMPILE_OPTIONS "-fobjc-arc"
                            SKIP_UNITY_BUILD_INCLUSION ON SKIP_PRECOMPILE_HEADERS ON)
set_source_files_properties("${CMAKE_SOURCE_DIR}/src/ios/ios_touch_state.cpp" TARGET_DIRECTORY ps2EntryRunner PROPERTIES
                            SKIP_UNITY_BUILD_INCLUSION ON)
# The game library (VCS_IOS_GAME_LIBRARY: ps2xRuntime's CMake made the target from the generated code): a dylib named for its
# game, its stamp (ios_game_stamp.cpp) compiled with the headers' hash and the game's id
if(TARGET ps2GameLibrary)
    target_include_directories(ps2GameLibrary PRIVATE "${CMAKE_SOURCE_DIR}/src")
    set_source_files_properties("${CMAKE_SOURCE_DIR}/src/ios/ios_game_stamp.cpp" TARGET_DIRECTORY ps2GameLibrary PROPERTIES
                                SKIP_UNITY_BUILD_INCLUSION ON SKIP_PRECOMPILE_HEADERS ON
                                COMPILE_DEFINITIONS "VCS_GAME_HEADERS_HASH=\"${VCS_GAME_HEADERS_HASH}\";VCS_GAME_ID=\"${VCS_GAME}\"")
    set_target_properties(ps2GameLibrary PROPERTIES OUTPUT_NAME "vcs_game_${VCS_GAME}"
                          LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib" INSTALL_NAME_DIR "@rpath")
endif()
if(VCS_IOS_GAME_LIBRARY)
    message(STATUS "iOS: ${VCS_IOS_PLATFORM} game library for ${VCS_GAME} (build the target ps2GameLibrary)")
else()
    message(STATUS "iOS: ${VCS_IOS_PLATFORM} app ${VCS_IOS_BUNDLE_ID} (the runtime), iOS ${VCS_IOS_MIN_OS}+")
endif()
