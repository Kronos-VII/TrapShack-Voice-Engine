cmake_minimum_required(VERSION 3.22)
project(TrapShackVoiceEngine VERSION 0.6.1 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
option(TVE_CORE_ONLY "Build standalone DSP test executable without JUCE" OFF)
enable_testing()
add_subdirectory(third_party/rnnoise)
add_library(tve_engine STATIC src/KeyboardCleanup.cpp)
target_include_directories(tve_engine PUBLIC src)
target_link_libraries(tve_engine PUBLIC tve_rnnoise)
set_target_properties(tve_engine PROPERTIES POSITION_INDEPENDENT_CODE ON)
add_executable(tve_core_tests tests/core_tests.cpp)
target_link_libraries(tve_core_tests PRIVATE tve_engine)
add_test(NAME tve_core_tests COMMAND tve_core_tests)
# Offline renderer for the before/after measurements in tests/measure.
add_executable(tve_render tests/render.cpp)
target_link_libraries(tve_render PRIVATE tve_engine)
target_compile_definitions(tve_render PRIVATE TVE_LEARNED_VOICE=1)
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
target_link_libraries(TrapShackVoiceEngine PRIVATE tve_engine juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
# Loads the finished bundle through a real VST3 host and checks it from outside.
juce_add_console_app(tve_host_tests PRODUCT_NAME "tve_host_tests")
target_sources(tve_host_tests PRIVATE tests/host_tests.cpp)
target_compile_definitions(tve_host_tests PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(tve_host_tests PRIVATE juce::juce_audio_processors
    PUBLIC juce::juce_recommended_config_flags)
add_dependencies(tve_host_tests TrapShackVoiceEngine_VST3)
get_target_property(tve_vst3_bundle TrapShackVoiceEngine_VST3 JUCE_PLUGIN_ARTEFACT_FILE)
add_test(NAME tve_host_tests COMMAND tve_host_tests "${tve_vst3_bundle}")
