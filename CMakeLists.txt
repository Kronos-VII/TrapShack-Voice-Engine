cmake_minimum_required(VERSION 3.22)
project(TrapShackVoiceEngine VERSION 0.3.1 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
option(TVE_CORE_ONLY "Build standalone DSP test executable without JUCE" OFF)
enable_testing()
add_executable(tve_core_tests tests/core_tests.cpp)
target_include_directories(tve_core_tests PRIVATE src)
add_test(NAME tve_core_tests COMMAND tve_core_tests)
if(TVE_CORE_ONLY)
    return()
endif()
# Use a local, verified JUCE source checkout if internet access is unavailable.
set(TVE_JUCE_PATH "" CACHE PATH "Optional path to a local JUCE source tree")
if(TVE_JUCE_PATH)
    add_subdirectory("${TVE_JUCE_PATH}" "${CMAKE_BINARY_DIR}/juce")
else()
    include(FetchContent)
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.6 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()
juce_add_plugin(TrapShackVoiceEngine
    COMPANY_NAME "TrapShack Audio"
    BUNDLE_ID com.trapshack.audio.voiceengine
    PLUGIN_MANUFACTURER_CODE TrSh
    PLUGIN_CODE TvEn
    FORMATS VST3 Standalone
    PRODUCT_NAME "TrapShack Voice Engine"
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx Dynamics Restoration)
target_sources(TrapShackVoiceEngine PRIVATE src/PluginProcessor.cpp src/PluginEditor.cpp)
target_compile_definitions(TrapShackVoiceEngine PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(TrapShackVoiceEngine PRIVATE juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
