cmake_minimum_required(VERSION 3.22)

project(thinkin VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(THINKIN_WITH_AAF   "Build AAF import (uses LibAAF, GPL-2.0-or-later)" ON)
option(THINKIN_BUILD_TESTS "Build the command-line test runner" ON)
option(THINKIN_BUILD_APP   "Build the thinkin application" ON)
set(THINKIN_JUCE_DIR   "" CACHE PATH "Use a local JUCE checkout instead of downloading it")
set(THINKIN_LIBAAF_DIR "" CACHE PATH "Use a local LibAAF checkout instead of downloading it")

include(FetchContent)

# ---------------------------------------------------------------- JUCE
if(THINKIN_JUCE_DIR)
    add_subdirectory(${THINKIN_JUCE_DIR} juce-build)
else()
    FetchContent_Declare(juce
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.4
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(juce)
endif()

# ---------------------------------------------------------------- LibAAF
if(THINKIN_WITH_AAF)
    include(cmake/LibAAF.cmake)
endif()

# ---------------------------------------------------------------- shared code
set(THINKIN_CORE_SOURCES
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

set(THINKIN_JUCE_MODULES
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_audio_devices
    juce::juce_audio_formats
    juce::juce_dsp
    juce::juce_gui_extra)

set(THINKIN_DEFINITIONS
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

function(thinkin_configure target)
    target_sources(${target} PRIVATE ${THINKIN_CORE_SOURCES})
    target_include_directories(${target} PRIVATE Source)
    target_compile_definitions(${target} PRIVATE ${THINKIN_DEFINITIONS})
    target_link_libraries(${target} PRIVATE ${THINKIN_JUCE_MODULES}
        juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
    if(THINKIN_WITH_AAF)
        target_compile_definitions(${target} PRIVATE THINKIN_WITH_AAF=1)
        target_link_libraries(${target} PRIVATE thinkin_libaaf)
    endif()
endfunction()

# ---------------------------------------------------------------- the app
if(THINKIN_BUILD_APP)
juce_add_gui_app(ThinkinDAW
    PRODUCT_NAME "thinkin"
    COMPANY_NAME "thinkin"
    VERSION ${PROJECT_VERSION}
    DOCUMENT_EXTENSIONS thinkin
    NEEDS_CURL FALSE
    NEEDS_WEB_BROWSER FALSE)

target_sources(ThinkinDAW PRIVATE
    Source/Main.cpp
    Source/UI/MainComponent.cpp
    Source/UI/ControlBar.cpp
    Source/UI/TracksArea.cpp
    Source/UI/ChannelStrip.cpp
    Source/UI/Inspector.cpp
    Source/UI/Mixer.cpp
    Source/UI/PianoRoll.cpp)
thinkin_configure(ThinkinDAW)
target_compile_definitions(ThinkinDAW PRIVATE
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:ThinkinDAW,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:ThinkinDAW,JUCE_VERSION>")
endif()

# ---------------------------------------------------------------- tests
if(THINKIN_BUILD_TESTS)
    juce_add_console_app(ThinkinTests PRODUCT_NAME "ThinkinTests")
    target_sources(ThinkinTests PRIVATE Tests/TestMain.cpp)
    thinkin_configure(ThinkinTests)
    target_compile_definitions(ThinkinTests PRIVATE
        THINKIN_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Tests/data")
    if(THINKIN_WITH_AAF)
        target_compile_definitions(ThinkinTests PRIVATE
            THINKIN_LIBAAF_TEST_DIR="${THINKIN_LIBAAF_SOURCE}/test/aaf")
    endif()
endif()
