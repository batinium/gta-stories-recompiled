# [android] The native libraries a game's app has besides its launcher (docs/ANDROID.md), for San Andreas and Bully. After
# add_subdirectory(src/platform, src/rhi, src/render).
include("${CMAKE_CURRENT_LIST_DIR}/smoke.cmake")

# libsaprobe.so: the launcher's device check (src/android/probe/vk_probe.cpp), run in a process of its own so a GPU
# driver that crashes can't take the launcher with it. Vulkan through the NDK's headers and dlopen; no SDL.
function(recomp_android_probe)
    add_library(saprobe SHARED "${CMAKE_SOURCE_DIR}/src/android/probe/vk_probe.cpp")
    target_link_libraries(saprobe PRIVATE log ${CMAKE_DL_LIBS})
    if(TARGET adrenotools)
        target_link_libraries(saprobe PRIVATE adrenotools)
        target_compile_definitions(saprobe PRIVATE SA_HAVE_ADRENOTOOLS=1)
    endif()
endfunction()

# libsa_buildmalloc.so: the compiler's allocator while the app builds the game pack (src/android/build_malloc.c); nothing links it
function(recomp_android_build_malloc)
    add_library(sa_buildmalloc SHARED EXCLUDE_FROM_ALL "${CMAKE_SOURCE_DIR}/src/android/build_malloc.c")
    target_compile_options(sa_buildmalloc PRIVATE -O2 -fno-builtin-malloc -fno-builtin-calloc -fno-builtin-realloc -fno-builtin-free)
endfunction()

# The game as libmain.so: SDL's activity calls SDL_main (src/android/game_main.cpp), which runs the game's main(): `main_file` is compiled
# with it renamed `main_name`, out of the unity batches so that the rename stays in it. ARGN: the game's own files (its host::androidApp()).
function(recomp_android_main main_file main_name)
    set(_own "${CMAKE_SOURCE_DIR}/src/android/game_main.cpp" "${CMAKE_SOURCE_DIR}/src/android/android_log.cpp" ${ARGN})
    set_target_properties(ps2EntryRunner PROPERTIES OUTPUT_NAME "main")
    target_sources(ps2EntryRunner PRIVATE ${_own})
    set_source_files_properties(${_own} TARGET_DIRECTORY ps2EntryRunner PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON SKIP_PRECOMPILE_HEADERS ON)
    if(SA_SPLIT)
        set_property(SOURCE "${CMAKE_SOURCE_DIR}/src/android/game_main.cpp" TARGET_DIRECTORY ps2EntryRunner APPEND PROPERTY
                     COMPILE_DEFINITIONS SA_ANDROID_SPLIT=1)
    endif()
    set_property(SOURCE "${main_file}" TARGET_DIRECTORY ps2EntryRunner APPEND PROPERTY COMPILE_DEFINITIONS "main=${main_name}")
    set_source_files_properties("${main_file}" TARGET_DIRECTORY ps2EntryRunner PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
    target_link_libraries(ps2EntryRunner PRIVATE "$<LINK_LIBRARY:WHOLE_ARCHIVE,SDL3::SDL3-static>" android log)
endfunction()
