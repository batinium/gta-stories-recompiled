# [sa] rcheevos (RetroAchievements' client library, MIT) for src/core/achievements: only what rc_client needs (the API
# request builders / response parsers, the trigger runtime, rc_client itself and the md5 the unlock signature uses). Not
# built: the file hashers (rhash/hash*.c, rc_client's RC_CLIENT_SUPPORTS_HASH off: the game computes its hash itself), the
# RAIntegration / external client glue, rc_libretro. Nothing here runs unless the game creates an rc_client (off by default).
#
# Pin: the official repository at tag v12.5.0, commit 1433173220a7eaede6a9ed7a18e94117be1821e0 (checked when the tag was
# taken, 2026-12-12). Offline / bundled builds put the tree in deps/rcheevos (tools/deps.py fetch: FETCHCONTENT_SOURCE_DIR_RCHEEVOS);
# the Android build takes it from tools/android_pins.py (SOURCES["rcheevos"], the same commit).
include(FetchContent)
FetchContent_Declare(
    rcheevos
    GIT_REPOSITORY "https://github.com/RetroAchievements/rcheevos.git"
    GIT_TAG "v12.5.0"
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(rcheevos)

file(GLOB _sa_rc_api "${rcheevos_SOURCE_DIR}/src/rapi/rc_api_common.c" "${rcheevos_SOURCE_DIR}/src/rapi/rc_api_runtime.c"
     "${rcheevos_SOURCE_DIR}/src/rapi/rc_api_user.c" "${rcheevos_SOURCE_DIR}/src/rapi/rc_api_info.c"
     "${rcheevos_SOURCE_DIR}/src/rapi/rc_api_editor.c")
file(GLOB _sa_rc_runtime "${rcheevos_SOURCE_DIR}/src/rcheevos/*.c")
add_library(sa_rcheevos STATIC
    ${_sa_rc_api} ${_sa_rc_runtime}
    "${rcheevos_SOURCE_DIR}/src/rc_client.c"
    "${rcheevos_SOURCE_DIR}/src/rc_compat.c"
    "${rcheevos_SOURCE_DIR}/src/rc_util.c"
    "${rcheevos_SOURCE_DIR}/src/rc_version.c"
    "${rcheevos_SOURCE_DIR}/src/rhash/md5.c")
# [sa] not PUBLIC: the game's target also compiles the converted code, whose command must stay (the parent's CMakeLists.txt, _sa_own)
target_include_directories(sa_rcheevos PRIVATE "${rcheevos_SOURCE_DIR}/include")
set_target_properties(sa_rcheevos PROPERTIES SA_HEADERS "${rcheevos_SOURCE_DIR}/include")
target_include_directories(sa_rcheevos PRIVATE "${rcheevos_SOURCE_DIR}/src" "${rcheevos_SOURCE_DIR}/src/rcheevos"
                           "${rcheevos_SOURCE_DIR}/src/rapi" "${rcheevos_SOURCE_DIR}/src/rhash")
set_target_properties(sa_rcheevos PROPERTIES C_STANDARD 99 POSITION_INDEPENDENT_CODE ON)
if(NOT MSVC)
    target_compile_options(sa_rcheevos PRIVATE -O2 -w)
else()
    target_compile_options(sa_rcheevos PRIVATE /W0)
endif()
if(MINGW) # rc_client.c reads the time with clock_gettime, which llvm-mingw keeps in winpthreads: the linker needs it after this library
    target_link_libraries(sa_rcheevos PUBLIC winpthread)
endif()
