# Builds LibAAF (https://github.com/agfline/LibAAF, GPL-2.0-or-later) as a
# static library. Only the sources are fetched; LibAAF's own CMake project is
# not used because it builds tools, docs and tests we do not need.

if(CADENCE_LIBAAF_DIR)
    set(CADENCE_LIBAAF_SOURCE ${CADENCE_LIBAAF_DIR})
else()
    FetchContent_Declare(libaaf
        GIT_REPOSITORY https://github.com/agfline/LibAAF.git
        GIT_TAG        7925dff4026be06b4edfacdfe458887c2d6503ca
        SOURCE_SUBDIR  do-not-add-subdirectory)
    FetchContent_MakeAvailable(libaaf)
    set(CADENCE_LIBAAF_SOURCE ${libaaf_SOURCE_DIR})
endif()
set(CADENCE_LIBAAF_SOURCE ${CADENCE_LIBAAF_SOURCE} PARENT_SCOPE)

set(LIBAAF_VERSION "v1.0-cadence")
configure_file(${CADENCE_LIBAAF_SOURCE}/src/version.h.in
               ${CMAKE_BINARY_DIR}/libaaf-generated/libaaf/version.h @ONLY)

set(_aaf ${CADENCE_LIBAAF_SOURCE}/src)
add_library(cadence_libaaf STATIC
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

target_include_directories(cadence_libaaf PUBLIC
    ${CADENCE_LIBAAF_SOURCE}/include
    ${CMAKE_BINARY_DIR}/libaaf-generated)
set_target_properties(cadence_libaaf PROPERTIES C_STANDARD 99 POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_definitions(cadence_libaaf PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(cadence_libaaf PRIVATE /W0)
else()
    target_compile_definitions(cadence_libaaf PRIVATE _XOPEN_SOURCE=500 _DEFAULT_SOURCE)
    target_compile_options(cadence_libaaf PRIVATE -w)
endif()
if(NOT WIN32)
    target_link_libraries(cadence_libaaf PUBLIC m)
endif()
