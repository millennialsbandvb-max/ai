cmake_minimum_required(VERSION 3.22)

project(thinkin VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(THINKIN_WITH_AAF   "Build AAF import (uses LibAAF, GPL-2.0-or-later)" ON)
option(THINKIN_BUILD_TESTS "Build the command-line test runner" ON)
option(THINKIN_BUILD_APP   "Build the thinkin application" ON)
option(THINKIN_WITH_ASIO  "Windows: build ASIO support (Steinberg ASIO SDK, used under GPL-3.0)" ON)
set(THINKIN_ASIO_SDK_DIR "" CACHE PATH "Use a local ASIO SDK folder instead of downloading it")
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

# ---------------------------------------------------------------- ASIO SDK (Windows)
# Steinberg publishes the ASIO SDK under GPL-3.0 as well as its own licence.
# ASIO lets multichannel interfaces (Behringer X18/XR18 and the like) expose
# all of their inputs and outputs; WASAPI usually shows only the first pair.
if(WIN32 AND THINKIN_WITH_ASIO)
    if(THINKIN_ASIO_SDK_DIR)
        set(THINKIN_ASIO_SDK ${THINKIN_ASIO_SDK_DIR})
    else()
        FetchContent_Declare(asiosdk
            URL      https://download.steinberg.net/sdk_downloads/ASIO-SDK_2.3.4_2025-10-15.zip
            URL_HASH SHA256=d5ebf0c20dd2c5f43771fd0c1418f4b361bf52434ee670097cfa6b3a335e2eca
            SOURCE_SUBDIR no-cmake-project-here)
        FetchContent_MakeAvailable(asiosdk)
        set(THINKIN_ASIO_SDK ${asiosdk_SOURCE_DIR})
    endif()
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
    Source/IO/Plist.cpp
    Source/Engine/SecondDevice.cpp
    Source/Dmx/SerialPort.cpp
    Source/Dmx/DmxOutput.cpp
    Source/Video/VideoDecoder.cpp
    Source/Video/VideoEngine.cpp)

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
    if(THINKIN_ASIO_SDK)
        target_include_directories(${target} PRIVATE ${THINKIN_ASIO_SDK}/common)
        target_compile_definitions(${target} PRIVATE JUCE_ASIO=1)
    endif()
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
    Source/UI/PianoRoll.cpp
    Source/UI/DmxEditor.cpp
    Source/UI/PerformView.cpp
    Source/UI/VideoWindows.cpp)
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
