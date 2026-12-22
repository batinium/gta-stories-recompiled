# What a phone's app and a game pack must agree on (docs/ANDROID.md, docs/IOS.md "The game pack"), for the games whose pack has a header
# of its own (src/android/pack_abi.h, games/bully/pack_abi.h).

# A hash of the runtime's headers, which fix the layout of everything the recompiled code touches, and of the pack's own header(s) `own`
# (relative to the source folder). tools/pack_abi_check.py makes the same one.
function(recomp_pack_interface out)
    file(GLOB_RECURSE _files CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/third_party/PS2Recomp/ps2xRuntime/include/*")
    foreach(own IN LISTS ARGN)
        list(APPEND _files "${CMAKE_SOURCE_DIR}/${own}")
    endforeach()
    list(SORT _files)
    set(_text "")
    foreach(_f IN LISTS _files)
        file(READ "${_f}" _content)
        string(REPLACE "\r\n" "\n" _content "${_content}") # a CRLF checkout is the same source
        string(SHA1 _h "${_content}")
        file(RELATIVE_PATH _rel "${CMAKE_SOURCE_DIR}" "${_f}")
        string(APPEND _text "${_rel} ${_h}\n")
    endforeach()
    string(SHA1 _hash "${_text}")
    string(SUBSTRING "${_hash}" 0 16 _hash)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_files})
    set(${out} "${_hash}" PARENT_SCOPE)
endfunction()

# libmain.so and the iPhone app: the pack's loader (src/android/pack_loader.cpp), with the interface id SA_PACK_ABI
function(recomp_pack_loader)
    set(_loader "${CMAKE_SOURCE_DIR}/src/android/pack_loader.cpp")
    target_sources(ps2EntryRunner PRIVATE "${_loader}")
    set_source_files_properties("${_loader}" TARGET_DIRECTORY ps2EntryRunner PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON
                                SKIP_PRECOMPILE_HEADERS ON COMPILE_DEFINITIONS "SA_PACK_ABI=\"${SA_PACK_ABI}\"")
endfunction()

# The number of `#define <name> <number>` in `file` (relative to the source folder)
function(recomp_pack_number out file name)
    file(STRINGS "${CMAKE_SOURCE_DIR}/${file}" _line REGEX "^#define ${name} [0-9]+")
    if(NOT _line MATCHES "^#define ${name} ([0-9]+)")
        message(FATAL_ERROR "${file} does not have #define ${name} <number>")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/${file}")
    set(${out} "${CMAKE_MATCH_1}" PARENT_SCOPE)
endfunction()
