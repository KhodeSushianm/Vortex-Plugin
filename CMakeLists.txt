cmake_minimum_required(VERSION 3.24)

project(Vortex VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

include(FetchContent)

# ---------------------------------------------------------------------------
# Dependencies (pinned to the latest stable releases)
# ---------------------------------------------------------------------------
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        9.0.7
    GIT_SHALLOW    TRUE)

FetchContent_Declare(
    rubberband
    GIT_REPOSITORY https://github.com/breakfastquay/rubberband.git
    GIT_TAG        v4.0.0
    GIT_SHALLOW    TRUE)

FetchContent_MakeAvailable(JUCE rubberband)

# Single-file Rubber Band build (built-in FFT + resampler, no extra deps).
add_library(rubberband_single STATIC
    ${rubberband_SOURCE_DIR}/single/RubberBandSingle.cpp)
target_include_directories(rubberband_single SYSTEM PUBLIC ${rubberband_SOURCE_DIR})
target_compile_definitions(rubberband_single PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
if(MSVC)
    target_compile_options(rubberband_single PRIVATE /w /bigobj)
endif()

# ---------------------------------------------------------------------------
# Plugin: Vortex (VST3 instrument)
# ---------------------------------------------------------------------------
juce_add_plugin(Vortex
    PRODUCT_NAME            "Vortex"
    COMPANY_NAME            "Vortex Audio"
    BUNDLE_ID               "com.vortexaudio.vortex"
    PLUGIN_MANUFACTURER_CODE Vrtx
    PLUGIN_CODE             Vtx1
    IS_SYNTH                TRUE
    NEEDS_MIDI_INPUT        TRUE
    NEEDS_MIDI_OUTPUT       FALSE
    IS_MIDI_EFFECT          FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    FORMATS                 VST3
    VST3_CATEGORIES         Instrument Synth)

target_sources(Vortex PRIVATE
    Source/Plugin/PluginProcessor.cpp
    Source/Plugin/PluginEditor.cpp
    Source/Core/OfflineStretch.cpp
    Source/Core/TestTone.cpp
    Source/Core/WavExport.cpp)

target_include_directories(Vortex PRIVATE Source)

target_compile_definitions(Vortex PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    VORTEX_VERSION="${PROJECT_VERSION}")

target_link_libraries(Vortex PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
    rubberband_single
    PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
# Tests (UI-independent core, run in CI)
# ---------------------------------------------------------------------------
juce_add_console_app(VortexTests PRODUCT_NAME "VortexTests")

target_sources(VortexTests PRIVATE
    Tests/TestMain.cpp
    Source/Core/OfflineStretch.cpp
    Source/Core/TestTone.cpp
    Source/Core/WavExport.cpp)

target_include_directories(VortexTests PRIVATE Source)

target_compile_definitions(VortexTests PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_STANDALONE_APPLICATION=1)

target_link_libraries(VortexTests PRIVATE
    juce::juce_audio_basics
    juce::juce_audio_formats
    juce::juce_core
    rubberband_single
    juce::juce_recommended_config_flags)

enable_testing()
add_test(NAME VortexTests COMMAND VortexTests)
