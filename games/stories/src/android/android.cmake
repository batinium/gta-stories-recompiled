# [android] GTA Stories' app (docs/ANDROID.md): one app for both cities. libmain.so without game code, the graphics test and the device
# check; and each city's generated code as a pack library of its own (VCS_GAME). tools/android.py --game stories configures it.
# Included by ../../game.cmake.
include("${CMAKE_SOURCE_DIR}/src/android/app.cmake")
set(_stories_android "${STORIES_DIR}/src/android")
recomp_android_smoke("GTA Stories Recompiled" "sa")
recomp_android_probe()
recomp_android_build_malloc()
recomp_android_main("${STORIES_DIR}/main.cpp" vcs_game_main "${_stories_android}/android_game.cpp" "${_stories_android}/cooling.cpp"
                    "${CMAKE_SOURCE_DIR}/src/android/feel.cpp")
if(NOT SA_SPLIT)
    return()
endif()
# What a pack must agree on with the app: the runtime's headers and the pack's description. Both cities have the same number, so the
# pack's game id (vcs, lcs) says which one it is for
recomp_pack_interface(SA_PACK_ABI "src/android/pack_abi.h")
file(WRITE "${CMAKE_BINARY_DIR}/sa_pack_abi.txt" "${SA_PACK_ABI}\n") # tools/android.py reads it
recomp_pack_loader()
if(TARGET ps2GameLibrary)
    set_target_properties(ps2GameLibrary PROPERTIES OUTPUT_NAME "${VCS_GAME}_game")
    file(GLOB _stories_own CONFIGURE_DEPENDS "${SA_GENERATED_DIR}/register_functions*.cpp")
    set_source_files_properties(${_stories_own} TARGET_DIRECTORY ps2GameLibrary PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
    set_source_files_properties(${_vcs_vu1} "${_stories_android}/pack_entry.cpp" TARGET_DIRECTORY ps2GameLibrary PROPERTIES
                                SKIP_UNITY_BUILD_INCLUSION ON SKIP_PRECOMPILE_HEADERS ON)
    set_property(SOURCE "${_stories_android}/pack_entry.cpp" TARGET_DIRECTORY ps2GameLibrary APPEND PROPERTY COMPILE_DEFINITIONS
                 "SA_PACK_ABI=\"${SA_PACK_ABI}\"" "SA_PACK_ELF_SHA1=\"${SA_PACK_ELF_SHA1}\"" "SA_PACK_SOURCE=\"${SA_PACK_SOURCE}\""
                 "SA_PACK_GAME=\"${VCS_GAME}\"")
    target_link_options(ps2GameLibrary PRIVATE "LINKER:--no-undefined") # what is missing in libmain.so fails here, not on the phone
endif()
