#pragma once

#include "Core/Analysis/AudioAnalyzer.h"
#include "Core/Arrangement.h"
#include "Core/ArrangementEngine.h"
#include "Core/AudioClip.h"
#include "Core/Stretcher.h"
#include "Core/TimeMap.h"

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace vortex::engine
{

/** Decodes a file into a planar clip; implemented by the JUCE adapter in the plugin. */
class IAudioDecoder
{
public:
    virtual ~IAudioDecoder() = default;

    virtual bool decode (const std::string& path,
                         AudioClip& output,
                         std::string* formatDescription,
                         std::string* error) = 0;
};

struct EngineRequest
{
    std::string inputPath;

    loop::LoopSettings loopSettings;
    analysis::AnalysisSettings analysisSettings;

    /** > 0 overrides the detected tempo (the "source BPM" field in the UI). */
    double manualSourceBpm = 0.0;

    /** Empty generates every style; otherwise only the requested styles. */
    std::vector<arrangement::VariationStyle> variationStyles;
    std::uint32_t variationSeed = 1;

    /** Intelligent structural plans generated from the same analysis features. */
    arrangement::ArrangementRequest arrangementRequest;
    bool generateIntelligentArrangements = true;

    int maxInputSeconds = 120;   // matches the decoder's 2-minute guard rail
    int maxChannels = 2;
};

enum class EngineStage
{
    Idle,
    Decoding,
    Analysing,
    Planning,
    Rendering,
    Done,
    Failed
};

const char* toString (EngineStage stage);

using ProgressCallback = std::function<void (EngineStage stage, float progress, const std::string& message)>;

struct EngineResult
{
    bool ok = false;
    std::string error;

    std::string sourceName;
    std::string sourceFormat;

    /**
        Shared, immutable decoded clip: one allocation serves the analysis pass,
        the render pass and the editor's audition instead of a copy per consumer.
    */
    std::shared_ptr<const AudioClip> source;

    analysis::AnalysisResult analysis;
    loop::LoopPlan plan;
    AudioClip loopAudio;

    /** Deterministic variations of `loopAudio` on the same slice grid. */
    std::vector<arrangement::LoopVariation> variations;

    /** Feature-aware event maps and their rendered, selectable audio outputs. */
    std::vector<arrangement::IntelligentArrangement> arrangements;
    std::vector<AudioClip> arrangementAudio;

    std::vector<std::string> warnings;

    double decodeMs = 0.0;
    double analysisMs = 0.0;
    double renderMs = 0.0;
};

/**
    The Phase 1 offline engine: import -> analyse -> time-map -> slice -> export.

    Deliberately synchronous and host-free: the plugin runs it on a worker thread,
    Tests/CoreTests.cpp runs it inline. Both share the exact same code path.
*/
class OfflineEngine
{
public:
    OfflineEngine (IAudioDecoder& decoder, IStretcher& stretcher);

    /** Import + analyse only, for the UI's "detected BPM" readout. */
    EngineResult loadAndAnalyze (const EngineRequest& request, const ProgressCallback& progress = {});

    /** Builds the plan, renders the loop and (optionally) its variations. */
    bool renderFromAnalysis (const AudioClip& source,
                             const analysis::AnalysisResult& analysis,
                             const EngineRequest& request,
                             loop::LoopPlan& plan,
                             AudioClip& renderedLoop,
                             std::vector<std::string>& warnings,
                             std::string* error,
                             const ProgressCallback& progress = {},
                             std::vector<arrangement::LoopVariation>* variations = nullptr,
                             const std::atomic<bool>* cancel = nullptr,
                             std::vector<arrangement::IntelligentArrangement>* arrangements = nullptr,
                             std::vector<AudioClip>* arrangementAudio = nullptr);

    /** Full pipeline. `cancel` is polled between stages and inside long renders. */
    EngineResult run (const EngineRequest& request,
                      const ProgressCallback& progress = {},
                      const std::atomic<bool>* cancel = nullptr);

    /** Effective source tempo: manual override, detected value, or the fallback. */
    static double resolveSourceBpm (const analysis::AnalysisResult& analysis, double manualBpm);

private:
    IAudioDecoder& decoderRef;
    IStretcher& stretcherRef;
};

} // namespace vortex::engine