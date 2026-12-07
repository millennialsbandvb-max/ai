cmake_minimum_required(VERSION 3.22)

project(Cadence VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(CADENCE_WITH_AAF   "Build AAF import (uses LibAAF, GPL-2.0-or-later)" ON)
option(CADENCE_BUILD_TESTS "Build the command-line test runner" ON)
option(CADENCE_BUILD_APP   "Build the Cadence application" ON)
set(CADENCE_JUCE_DIR   "" CACHE PATH "Use a local JUCE checkout instead of downloading it")
set(CADENCE_LIBAAF_DIR "" CACHE PATH "Use a local LibAAF checkout instead of downloading it")

include(FetchContent)

# ---------------------------------------------------------------- JUCE
if(CADENCE_JUCE_DIR)
    add_subdirectory(${CADENCE_JUCE_DIR} juce-build)
else()
    FetchContent_Declare(juce
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.4
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(juce)
endif()

# ---------------------------------------------------------------- LibAAF
if(CADENCE_WITH_AAF)
    include(cmake/LibAAF.cmake)
endif()

# ---------------------------------------------------------------- shared code
set(CADENCE_CORE_SOURCES
    Source/Model/Project.cpp
    Source/Engine/AudioEngine.cpp
    Source/Engine/AudioFileCache.cpp
    Source/Engine/SynthProcessor.cpp
    Source/Engine/PluginHost.cpp
    Source/IO/ProjectFile.cpp
    Source/IO/MidiIO.cpp
    Source/IO/StemsIO.cpp
    Source/IO/AafImport.cpp
    Source/IO/LogicPackageImport.cpp
    Source/IO/Plist.cpp)

set(CADENCE_JUCE_MODULES
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_audio_devices
    juce::juce_audio_formats
    juce::juce_dsp
    juce::juce_gui_extra)

set(CADENCE_DEFINITIONS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_LV2=0
    JUCE_PLUGINHOST_AU=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0
    JUCE_WASAPI=1
    JUCE_DIRECTSOUND=1
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_STRICT_REFCOUNTEDPOINTER=1)

function(cadence_configure target)
    target_sources(${target} PRIVATE ${CADENCE_CORE_SOURCES})
    target_include_directories(${target} PRIVATE Source)
    target_compile_definitions(${target} PRIVATE ${CADENCE_DEFINITIONS})
    target_link_libraries(${target} PRIVATE ${CADENCE_JUCE_MODULES}
        juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
    if(CADENCE_WITH_AAF)
        target_compile_definitions(${target} PRIVATE CADENCE_WITH_AAF=1)
        target_link_libraries(${target} PRIVATE cadence_libaaf)
    endif()
endfunction()

# ---------------------------------------------------------------- the app
if(CADENCE_BUILD_APP)
juce_add_gui_app(CadenceDAW
    PRODUCT_NAME "Cadence"
    COMPANY_NAME "Cadence"
    VERSION ${PROJECT_VERSION}
    DOCUMENT_EXTENSIONS cadproj
    NEEDS_CURL FALSE
    NEEDS_WEB_BROWSER FALSE)

target_sources(CadenceDAW PRIVATE
    Source/Main.cpp
    Source/UI/MainComponent.cpp
    Source/UI/ControlBar.cpp
    Source/UI/TracksArea.cpp
    Source/UI/ChannelStrip.cpp
    Source/UI/Inspector.cpp
    Source/UI/Mixer.cpp
    Source/UI/PianoRoll.cpp)
cadence_configure(CadenceDAW)
target_compile_definitions(CadenceDAW PRIVATE
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:CadenceDAW,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:CadenceDAW,JUCE_VERSION>")
endif()

# ---------------------------------------------------------------- tests
if(CADENCE_BUILD_TESTS)
    juce_add_console_app(CadenceTests PRODUCT_NAME "CadenceTests")
    target_sources(CadenceTests PRIVATE Tests/TestMain.cpp)
    cadence_configure(CadenceTests)
    target_compile_definitions(CadenceTests PRIVATE
        CADENCE_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Tests/data")
    if(CADENCE_WITH_AAF)
        target_compile_definitions(CadenceTests PRIVATE
            CADENCE_LIBAAF_TEST_DIR="${CADENCE_LIBAAF_SOURCE}/test/aaf")
    endif()
endif()
