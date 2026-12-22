# [android] libsmoke.so, the graphics test every game's app has (smoke_main.cpp): the platform layer, the Vulkan RHI and the
# presenter without the game. After add_subdirectory(src/platform, src/rhi, src/render). NAME: the app's name; TAG: its logcat tag.
function(recomp_android_smoke NAME TAG)
    add_library(smoke SHARED "${CMAKE_SOURCE_DIR}/src/android/smoke_main.cpp" "${CMAKE_SOURCE_DIR}/src/android/android_log.cpp")
    target_include_directories(smoke PRIVATE "${CMAKE_SOURCE_DIR}/src")
    target_compile_definitions(smoke PRIVATE "SA_SMOKE_NAME=\"${NAME}\"" "SA_SMOKE_TAG=\"${TAG}\"")
    target_link_libraries(smoke PRIVATE sa_render sa_platform "$<LINK_LIBRARY:WHOLE_ARCHIVE,SDL3::SDL3-static>" android log)
endfunction()
