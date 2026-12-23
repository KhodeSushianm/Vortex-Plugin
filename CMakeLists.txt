cmake_minimum_required(VERSION 3.24)

project(Vortex VERSION 1.4.0 LANGUAGES C CXX)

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
# Core: portable import -> analyse -> time-map -> slice -> export engine
# Deliberately JUCE-free so it can be unit-tested without a plugin host
# (Tests/CoreTests.cpp). The plugin and the tests link the very same library.
# ---------------------------------------------------------------------------
add_library(VortexCore STATIC
    Source/Core/AudioClip.cpp
    Source/Core/WavIo.cpp
    Source/Core/TimeMap.cpp
    Source/Core/Stretcher.cpp
    Source/Core/LoopRenderer.cpp
    Source/Core/PreviewPlayback.cpp
    Source/Core/Arrangement.cpp
    Source/Core/ArrangementEngine.cpp
    Source/Core/Chops.cpp
    Source/Core/Fx.cpp
    Source/Core/LoopExporter.cpp
    Source/Core/OfflineEngine.cpp
    Source/Core/Dsp/Fft.cpp
    Source/Core/Analysis/OnsetDetector.cpp
    Source/Core/Analysis/TempoEstimator.cpp
    Source/Core/Analysis/KeyDetector.cpp
    Source/Core/Analysis/AudioAnalyzer.cpp
    Source/Core/Analysis/SliceFeatureExtractor.cpp
    Source/Core/MusicalEvent.cpp)

set_target_properties(VortexCore PROPERTIES
    CXX_STANDARD 23
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF)

target_include_directories(VortexCore PUBLIC Source)
target_compile_features(VortexCore PUBLIC cxx_std_23)

if(MSVC)
    target_compile_options(VortexCore PRIVATE /W4 /permissive- /utf-8)
else()
    target_compile_options(VortexCore PRIVATE -Wall -Wextra)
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
    Source/Plugin/UI/OnyxControls.cpp
    Source/Adapters/JuceFileDecoder.cpp
    Source/Adapters/RubberBandStretcher.cpp)

target_include_directories(Vortex PRIVATE Source)

if(MSVC)
    # The UI strings are UTF-8; without this MSVC reads them in the system code page.
    target_compile_options(Vortex PRIVATE /utf-8)
endif()

target_compile_definitions(Vortex PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    VORTEX_VERSION="${PROJECT_VERSION}")

target_link_libraries(Vortex PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
    VortexCore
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
    Source/Adapters/JuceFileDecoder.cpp
    Source/Adapters/RubberBandStretcher.cpp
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
    VortexCore
    rubberband_single
    juce::juce_recommended_config_flags)

# The engine tests need nothing but a C++23 compiler: no JUCE, no device, no host.
add_executable(VortexCoreTests Tests/CoreTests.cpp)
target_link_libraries(VortexCoreTests PRIVATE VortexCore)

set_target_properties(VortexCoreTests PROPERTIES
    CXX_STANDARD 23
    CXX_STANDARD_REQUIRED ON)

if(MSVC)
    target_compile_options(VortexCoreTests PRIVATE /W4 /permissive- /utf-8)
endif()

# Lightweight benchmark target for the baseline and optimisation items. It runs
# the real Rubber Band adapter on a deterministic synthetic sample and prints
# timings + estimated memory for the CI job summary.
add_executable(VortexBenchmark
    Tests/Benchmark.cpp
    Source/Adapters/RubberBandStretcher.cpp)

target_include_directories(VortexBenchmark PRIVATE Source)
target_link_libraries(VortexBenchmark PRIVATE VortexCore rubberband_single)
target_compile_features(VortexBenchmark PRIVATE cxx_std_23)

if(MSVC)
    target_compile_options(VortexBenchmark PRIVATE /W4 /permissive- /utf-8)
endif()

# CI builds named targets only, so the core tests and benchmark ride along with
# the JUCE test binary: that keeps them in the build/ctest run without touching
# the workflow file's target list.
add_dependencies(VortexTests VortexCoreTests VortexBenchmark)

enable_testing()
add_test(NAME VortexCoreTests COMMAND VortexCoreTests)
add_test(NAME VortexTests COMMAND VortexTests)
