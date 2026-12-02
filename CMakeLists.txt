cmake_minimum_required(VERSION 3.22)

project(SoloRender VERSION 1.0.3 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")

    # Universeel (arm64 + x86_64). Een lege cache-waarde (bijv. van een eerdere
    # configure) telt niet als keuze: dan zetten we hem alsnog hard.
    if (NOT CMAKE_OSX_ARCHITECTURES)
        set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal binary" FORCE)
    endif()
endif()

option(SOLORENDER_TESTS "Build the JUCE-free core tests" ON)

#==============================================================================
# Core tests - no JUCE, so they build in a couple of seconds.
#==============================================================================
if (SOLORENDER_TESTS)
    enable_testing()

    add_executable(SoloRenderCoreTests
        tests/core_tests.cpp
        Source/Core/SoloSheet.cpp
        Source/Core/SumToMaster.cpp
        Source/Core/WavRecorder.cpp)

    target_include_directories(SoloRenderCoreTests PRIVATE Source/Core)
    set_target_properties(SoloRenderCoreTests PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED ON)

    find_package(Threads REQUIRED)
    target_link_libraries(SoloRenderCoreTests PRIVATE Threads::Threads)

    add_test(NAME core COMMAND SoloRenderCoreTests)
endif()

#==============================================================================
# The plugin
#==============================================================================
include(FetchContent)

FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.15
    GIT_SHALLOW TRUE)

FetchContent_MakeAvailable(JUCE)

juce_add_plugin(SoloRender
    COMPANY_NAME "SoloRender"
    BUNDLE_ID "com.solorender.plugin"
    PLUGIN_MANUFACTURER_CODE Sren
    PLUGIN_CODE Sr01
    FORMATS VST3 AU Standalone
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD TRUE
    VST3_CATEGORIES "Tools"
    AU_MAIN_TYPE "kAudioUnitType_Effect")

# Het FL-script zit ingebakken in de plugin: die installeert en vernieuwt het zelf.
juce_add_binary_data(SoloRenderData SOURCES fl-script/device_SoloRender.py)

target_sources(SoloRender PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/FlBridge.cpp
    Source/FlAutomation_other.cpp
    Source/Core/SoloSheet.cpp
    Source/Core/SumToMaster.cpp
    Source/Core/WavRecorder.cpp)

target_compile_definitions(SoloRender PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

if (APPLE)
    target_sources(SoloRender PRIVATE Source/FlAutomation.mm)
endif()

# Uncomment only if you own a JUCE licence that allows hiding the splash screen.
# target_compile_definitions(SoloRender PUBLIC JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(SoloRender
    PRIVATE
        SoloRenderData
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

#==============================================================================
# Nagebootste FL-export: de echte plugincode in een kleine host (geen FL nodig).
#==============================================================================
if (SOLORENDER_TESTS)
    juce_add_console_app(SoloRenderSimTest PRODUCT_NAME "SoloRenderSimTest")

    target_sources(SoloRenderSimTest PRIVATE
        tests/host_sim_test.cpp
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/FlBridge.cpp
        Source/FlAutomation_other.cpp
        Source/Core/SoloSheet.cpp
        Source/Core/SumToMaster.cpp
        Source/Core/WavRecorder.cpp)

    if (APPLE)
        target_sources(SoloRenderSimTest PRIVATE Source/FlAutomation.mm)
    endif()

    target_compile_definitions(SoloRenderSimTest PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_MODAL_LOOPS_PERMITTED=1)

    target_link_libraries(SoloRenderSimTest PRIVATE
        SoloRenderData
        juce::juce_audio_utils
        juce::juce_recommended_config_flags)

    add_test(NAME host_sim COMMAND SoloRenderSimTest)
endif()
