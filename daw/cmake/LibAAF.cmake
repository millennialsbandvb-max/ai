# Builds LibAAF (https://github.com/agfline/LibAAF, GPL-2.0-or-later) as a
# static library. Only the sources are fetched; LibAAF's own CMake project is
# not used because it builds tools, docs and tests we do not need.

if(THINKIN_LIBAAF_DIR)
    set(THINKIN_LIBAAF_SOURCE ${THINKIN_LIBAAF_DIR})
else()
    FetchContent_Declare(libaaf
        GIT_REPOSITORY https://github.com/agfline/LibAAF.git
        GIT_TAG        7925dff4026be06b4edfacdfe458887c2d6503ca
        SOURCE_SUBDIR  do-not-add-subdirectory)
    FetchContent_MakeAvailable(libaaf)
    set(THINKIN_LIBAAF_SOURCE ${libaaf_SOURCE_DIR})
endif()
set(THINKIN_LIBAAF_SOURCE ${THINKIN_LIBAAF_SOURCE} PARENT_SCOPE)

set(LIBAAF_VERSION "v1.0-thinkin")
configure_file(${THINKIN_LIBAAF_SOURCE}/src/version.h.in
               ${CMAKE_BINARY_DIR}/libaaf-generated/libaaf/version.h @ONLY)

set(_aaf ${THINKIN_LIBAAF_SOURCE}/src)
add_library(thinkin_libaaf STATIC
    ${_aaf}/LibCFB/LibCFB.c
    ${_aaf}/LibCFB/CFBDump.c
    ${_aaf}/AAFCore/AAFCore.c
    ${_aaf}/AAFCore/AAFClass.c
    ${_aaf}/AAFCore/AAFToText.c
    ${_aaf}/AAFCore/AAFDump.c
    ${_aaf}/AAFIface/AAFIface.c
    ${_aaf}/AAFIface/AAFIParser.c
    ${_aaf}/AAFIface/AAFIEssenceFile.c
    ${_aaf}/AAFIface/RIFFParser.c
    ${_aaf}/AAFIface/URIParser.c
    ${_aaf}/AAFIface/ProTools.c
    ${_aaf}/AAFIface/Resolve.c
    ${_aaf}/AAFIface/MediaComposer.c
    ${_aaf}/common/utils.c
    ${_aaf}/common/log.c)

target_include_directories(thinkin_libaaf PUBLIC
    ${THINKIN_LIBAAF_SOURCE}/include
    ${CMAKE_BINARY_DIR}/libaaf-generated)
set_target_properties(thinkin_libaaf PROPERTIES C_STANDARD 99 POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_definitions(thinkin_libaaf PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(thinkin_libaaf PRIVATE /W0)
else()
    target_compile_definitions(thinkin_libaaf PRIVATE _XOPEN_SOURCE=500 _DEFAULT_SOURCE)
    target_compile_options(thinkin_libaaf PRIVATE -w)
endif()
if(NOT WIN32)
    target_link_libraries(thinkin_libaaf PUBLIC m)
endif()
