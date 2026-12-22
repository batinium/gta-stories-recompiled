# [sa] libchdr (BSD-3-Clause): reads compressed disc images (.chd) for src/disc/chd_reader.cpp, in the game and in the launcher.
# Its sources carry the decoders: LZMA SDK and miniz (zlib's format), zstd, dr_flac; nothing is taken from the system.
#
# Pin: a commit of the official repository (2026-11-28), not its only tag: v0.3.0 (April) takes 256 MB of memory for each LZMA file and
# has no guard against broken files yet. Offline / bundled builds put the tree in deps/libchdr (tools/deps.py fetch:
# FETCHCONTENT_SOURCE_DIR_LIBCHDR); the Android build takes it from tools/android_pins.py (SOURCES["libchdr"], the same commit).
include(FetchContent)
FetchContent_Declare(
    libchdr
    GIT_REPOSITORY "https://github.com/rtissera/libchdr.git"
    GIT_TAG "72db197125ab29f1ef3bec4066884ec0e10851c8"
    SOURCE_SUBDIR "sa-none" # the files only: its own CMakeLists.txt has options and targets (zstd, miniz) this build does not want
)
FetchContent_MakeAvailable(libchdr)

file(GLOB _sa_chdr_sources "${libchdr_SOURCE_DIR}/src/*.c")
file(GLOB _sa_chdr_decoders "${libchdr_SOURCE_DIR}/deps/lzma-*/src/LzmaDec.c" "${libchdr_SOURCE_DIR}/deps/miniz-*/miniz.c"
     "${libchdr_SOURCE_DIR}/deps/zstd-*/zstddeclib.c")
file(GLOB _sa_chdr_includes "${libchdr_SOURCE_DIR}/deps/lzma-*/include" "${libchdr_SOURCE_DIR}/deps/miniz-*" "${libchdr_SOURCE_DIR}/deps/zstd-*")
list(LENGTH _sa_chdr_decoders _sa_chdr_count)
if(NOT _sa_chdr_count EQUAL 3)
    message(FATAL_ERROR "libchdr: its decoders are not where they were (${libchdr_SOURCE_DIR}/deps)")
endif()
add_library(sa_chdr STATIC ${_sa_chdr_sources} ${_sa_chdr_decoders})
# not PUBLIC: the game's target also compiles the converted code, whose command must stay (as third_party/rcheevos)
target_include_directories(sa_chdr PRIVATE "${libchdr_SOURCE_DIR}/include" ${_sa_chdr_includes})
set_target_properties(sa_chdr PROPERTIES SA_HEADERS "${libchdr_SOURCE_DIR}/include" POSITION_INDEPENDENT_CODE ON
                      C_STANDARD 99 C_EXTENSIONS ON UNITY_BUILD OFF)
# no name leaves the library: the game has a dr_flac of its own (third_party/audio_decoders)
target_compile_definitions(sa_chdr PRIVATE CHD_EXPORT= DRFLAC_API=static DRFLAC_PRIVATE=static
    MINIZ_NO_ARCHIVE_APIS MINIZ_NO_DEFLATE_APIS MINIZ_NO_STDIO MINIZ_NO_TIME
    ZSTDLIB_VISIBLE=ZSTDLIB_HIDDEN ZSTDERRORLIB_VISIBLE=ZSTDERRORLIB_HIDDEN)
if(MSVC)
    target_compile_definitions(sa_chdr PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(sa_chdr PRIVATE /W0)
else()
    target_compile_options(sa_chdr PRIVATE -O2 -w)
endif()
