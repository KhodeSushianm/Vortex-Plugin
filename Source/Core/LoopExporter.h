#pragma once

#include "Core/Analysis/KeyDetector.h"
#include "Core/AudioClip.h"
#include "Core/TimeMap.h"

#include <string>
#include <vector>

namespace vortex::io
{

struct ExportSettings
{
    std::string directory;
    std::string baseName = "Vortex Loop";
    bool writeSlices = false;   // also emit one WAV per slice
    std::string variantSuffix;  // optional style suffix, e.g. "Drop"
};

struct ExportResult
{
    std::string loopPath;
    std::vector<std::string> slicePaths;
    int sliceCount = 0;
};

/** Strips path separators and characters that are illegal on Windows. */
std::string sanitiseBaseName (const std::string& name);

/** "Vortex Loop_120bpm_4bar_Cmaj.wav" (key suffix omitted when unknown; an
    optional variant suffix is appended, e.g. "..._Cmaj_Drop.wav"). */
std::string buildLoopFileName (const std::string& baseName,
                               double bpm,
                               int keyRoot,
                               bool minor,
                               int bars,
                               const std::string& variantSuffix = {});

/**
    Writes the rendered loop as 24-bit WAV with an `acid` chunk, so FL Studio
    imports it with the right tempo, bar count and root note instead of treating
    it as a generic one-shot.
*/
bool exportLoop (const AudioClip& loop,
                 const loop::LoopPlan& plan,
                 const analysis::KeyResult& key,
                 const ExportSettings& settings,
                 ExportResult& result,
                 std::string* error = nullptr);

} // namespace vortex::io