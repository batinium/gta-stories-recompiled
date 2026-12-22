# sa_windows_utf8(<target>): the program runs with UTF-8 as its 8-bit text encoding on Windows 10 1903 and newer
# (win_utf8.manifest). Without it argv, getenv, fopen and std::filesystem::path::string() use the computer's own code
# page: in a folder or user name with letters that page lacks (Cyrillic on a Western Windows, or any accent read as
# UTF-8 by util/u8path.h) the game and the launcher could not open their files and closed at the start.
set(SA_WIN_UTF8_DIR "${CMAKE_CURRENT_LIST_DIR}")
function(sa_windows_utf8 target)
    if(NOT WIN32 OR NOT TARGET ${target})
        return()
    endif()
    if(MSVC) # CMake hands a .manifest to the linker; a resource would be a second one
        target_sources(${target} PRIVATE "${SA_WIN_UTF8_DIR}/win_utf8.manifest")
    else()
        enable_language(RC)
        target_sources(${target} PRIVATE "${SA_WIN_UTF8_DIR}/win_utf8.rc")
        set_source_files_properties("${SA_WIN_UTF8_DIR}/win_utf8.rc" TARGET_DIRECTORY ${target}
                                    PROPERTIES OBJECT_DEPENDS "${SA_WIN_UTF8_DIR}/win_utf8.manifest" SKIP_UNITY_BUILD_INCLUSION ON)
    endif()
endfunction()
