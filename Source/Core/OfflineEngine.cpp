#include "Core/OfflineEngine.h"
#include "Core/LoopRenderer.h"
#include "Core/TempoMath.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace vortex::engine
{

namespace
{

using Clock = std::chrono::steady_clock;

double elapsedMs (Clock::time_point start)
{
    return std::chrono::duration<double, std::milli> (Clock::now() - start).count();
}

std::string fileNameOf (const std::string& path)
{
    const auto slash = path.find_last_of ("/\\");
    return slash == std::string::npos ? path : path.substr (slash + 1);
}

void report (const ProgressCallback& progress, EngineStage stage, float value, const std::string& message)
{
    if (progress)
        progress (stage, value, message);
}

} // namespace

const char* toString (EngineStage stage)
{
    switch (stage)
    {
        case EngineStage::Idle:      return "idle";
        case EngineStage::Decoding:  return "decoding";
        case EngineStage::Analysing: return "analysing";
        case EngineStage::Planning:  return "planning";
        case EngineStage::Rendering: return "rendering";
        case EngineStage::Done:      return "done";
        case EngineStage::Failed:    return "failed";
    }

    return "unknown";
}

OfflineEngine::OfflineEngine (IAudioDecoder& decoder, IStretcher& stretcher)
    : decoderRef (decoder), stretcherRef (stretcher)
{
}

double OfflineEngine::resolveSourceBpm (const analysis::AnalysisResult& analysis, double manualBpm)
{
    if (tempo::isValidSourceBpm (manualBpm))
        return manualBpm;

    if (analysis.valid && analysis.bpm > 0.0)
        return analysis.bpm;

    return 120.0;
}

EngineResult OfflineEngine::loadAndAnalyze (const EngineRequest& request, const ProgressCallback& progress)
{
    EngineResult result;

    if (request.inputPath.empty())
    {
        result.error = "no input file";
        report (progress, EngineStage::Failed, 0.0f, result.error);
        return result;
    }

    result.sourceName = fileNameOf (request.inputPath);

    // --- decode -------------------------------------------------------------
    report (progress, EngineStage::Decoding, 0.1f, "reading " + result.sourceName);

    const auto decodeStart = Clock::now();
    std::string format;
    std::string decodeError;

    AudioClip decoded;

    if (! decoderRef.decode (request.inputPath, decoded, &format, &decodeError))
    {
        result.error = decodeError.empty() ? "could not decode the sample" : decodeError;
        report (progress, EngineStage::Failed, 0.0f, result.error);
        return result;
    }

    result.decodeMs = elapsedMs (decodeStart);
    result.sourceFormat = format;

    if (decoded.isEmpty())
    {
        result.error = "decoded sample is empty";
        report (progress, EngineStage::Failed, 0.0f, result.error);
        return result;
    }

    if (request.maxChannels > 0 && decoded.numChannels() > request.maxChannels)
    {
        result.warnings.push_back ("sample has more than " + std::to_string (request.maxChannels)
                                   + " channels; extra channels were dropped");
        clampChannelCount (decoded, request.maxChannels);
    }

    if (request.maxInputSeconds > 0 && decoded.durationSeconds() > static_cast<double> (request.maxInputSeconds))
    {
        result.error = "sample is longer than " + std::to_string (request.maxInputSeconds)
                     + " s; trim it before importing";
        report (progress, EngineStage::Failed, 0.0f, result.error);
        return result;
    }

    // --- analyse ------------------------------------------------------------
    report (progress, EngineStage::Analysing, 0.35f, "analysing tempo, key and transients");

    const auto analysisStart = Clock::now();
    result.source = std::make_shared<const AudioClip> (std::move (decoded));

    result.analysis = analysis::analyzeClip (*result.source, request.analysisSettings);
    result.analysisMs = elapsedMs (analysisStart);

    result.warnings.insert (result.warnings.end(), result.analysis.warnings.begin(), result.analysis.warnings.end());

    if (! result.analysis.valid)
    {
        result.error = result.analysis.error.empty() ? "analysis failed" : result.analysis.error;
        report (progress, EngineStage::Failed, 0.0f, result.error);
        return result;
    }

    result.ok = true;
    report (progress, EngineStage::Analysing, 0.55f, "analysed");
    return result;
}

bool OfflineEngine::renderFromAnalysis (const AudioClip& source,
                                        const analysis::AnalysisResult& analysis,
                                        const EngineRequest& request,
                                        loop::LoopPlan& plan,
                                        AudioClip& renderedLoop,
                                        std::vector<std::string>& warnings,
                                        std::string* error,
                                        const ProgressCallback& progress,
                                        std::vector<arrangement::LoopVariation>* variations,
                                        const std::atomic<bool>* cancel,
                                        std::vector<arrangement::IntelligentArrangement>* arrangements,
                                        std::vector<AudioClip>* arrangementAudio)
{
    auto cancelled = [cancel]
    {
        return cancel != nullptr && cancel->load();
    };

    auto failCancelled = [&] (std::string* errorOut)
    {
        if (errorOut != nullptr)
            *errorOut = "cancelled";

        report (progress, EngineStage::Failed, 0.0f, "cancelled");
        return false;
    };

    if (cancelled())
        return failCancelled (error);

    const auto sourceBpm = resolveSourceBpm (analysis, request.manualSourceBpm);

    report (progress, EngineStage::Planning, 0.6f, "building the time map");

    // Analyse the trimmed content, not the raw file: silence at the head would
    // otherwise be baked into every slice.
    const auto trimStart = analysis.contentStart > 0 ? analysis.contentStart : 0;
    const auto trimFrames = (analysis.contentEnd > trimStart) ? analysis.contentEnd - trimStart : source.numFrames();

    auto content = extractRange (source, trimStart, trimFrames);

    if (content.isEmpty())
        content = source;

    const auto trimOffsetSeconds = static_cast<double> (trimStart) / source.sampleRate;

    // Re-base onsets onto the trimmed content so transient snapping lines up.
    std::vector<double> relativeOnsets;
    relativeOnsets.reserve (analysis.onsets.size());

    for (const auto t : analysis.onsets)
    {
        const auto relative = t - trimOffsetSeconds;

        if (relative > 0.0)
            relativeOnsets.push_back (relative);
    }

    plan = loop::makeLoopPlan (content, sourceBpm, request.loopSettings, &relativeOnsets);

    if (! plan.valid)
    {
        if (error != nullptr)
            *error = plan.error.empty() ? "could not build the loop plan" : plan.error;

        report (progress, EngineStage::Failed, 0.0f, "time map failed");
        return false;
    }

    warnings.insert (warnings.end(), plan.warnings.begin(), plan.warnings.end());
    arrangement::applyKeyContext (plan, analysis.key, &warnings);

    if (cancelled())
        return failCancelled (error);

    report (progress, EngineStage::Rendering, 0.75f, "stretching " + std::to_string (plan.bars) + " bars");

    loop::RenderSettings renderSettings;
    loop::RenderedLoop rendered;
    std::string renderError;

    if (! loop::renderLoop (content, plan, stretcherRef, renderSettings, rendered, &renderError, cancel))
    {
        if (cancelled())
            return failCancelled (error);

        if (error != nullptr)
            *error = renderError.empty() ? "render failed" : renderError;

        report (progress, EngineStage::Failed, 0.0f, "render failed");
        return false;
    }

    renderedLoop = std::move (rendered.audio);

    if (variations != nullptr)
    {
        if (plan.variableSlices)
        {
            variations->clear();
        }
        else
        {
            if (cancelled())
                return failCancelled (error);

            report (progress, EngineStage::Rendering, 0.9f, "building variations");

            arrangement::VariationRequest variationRequest;
            variationRequest.styles = request.variationStyles;
            variationRequest.baseSeed = request.variationSeed;

            std::string variationError;

            if (! arrangement::generateVariations (renderedLoop, plan, analysis.key,
                                                   variationRequest, *variations, &variationError, cancel))
            {
                if (cancelled())
                    return failCancelled (error);

                if (error != nullptr)
                    *error = variationError.empty() ? "variation generation failed" : variationError;

                report (progress, EngineStage::Failed, 0.0f, "variations failed");
                return false;
            }
        }
    }

    if (! plan.variableSlices && request.generateIntelligentArrangements && arrangements != nullptr && arrangementAudio != nullptr)
    {
        if (cancelled()) return failCancelled (error);
        report (progress, EngineStage::Planning, 0.94f, "planning intelligent arrangements");
        auto arrangementRequest = request.arrangementRequest;
        arrangementRequest.bars = plan.bars;
        arrangementRequest.seed = request.variationSeed;
        std::vector<arrangement::IntelligentArrangement> plans;
        std::vector<AudioClip> audioMaps;
        std::string arrangementError;
        if (! arrangement::generateIntelligentArrangements (plan, analysis.sliceFeatures, arrangementRequest,
                                                             plans, &arrangementError, cancel))
        {
            if (error != nullptr) *error = arrangementError.empty() ? "intelligent arrangement planning failed" : arrangementError;
            report (progress, EngineStage::Failed, 0.0f, "arrangement planning failed");
            return false;
        }
        audioMaps.reserve (plans.size());
        for (const auto& arrangementPlan : plans)
        {
            if (cancelled()) return failCancelled (error);
            AudioClip audio;
            if (! arrangement::renderIntelligentArrangementAudio (renderedLoop, plan, arrangementPlan,
                                                                    audio, &arrangementError, cancel))
            {
                if (error != nullptr) *error = arrangementError.empty() ? "intelligent arrangement rendering failed" : arrangementError;
                report (progress, EngineStage::Failed, 0.0f, "arrangement rendering failed");
                return false;
            }
            audioMaps.push_back (std::move (audio));
        }
        *arrangements = std::move (plans);
        *arrangementAudio = std::move (audioMaps);
    }
    if (cancelled()) return failCancelled (error);
    return true;
}

EngineResult OfflineEngine::run (const EngineRequest& request,
                                 const ProgressCallback& progress,
                                 const std::atomic<bool>* cancel)
{
    auto result = loadAndAnalyze (request, progress);

    if (! result.ok)
        return result;

    if (cancel != nullptr && cancel->load())
    {
        result.ok = false;
        result.error = "cancelled";
        return result;
    }

    const auto renderStart = Clock::now();

    std::string renderError;

    if (result.source == nullptr
        || ! renderFromAnalysis (*result.source, result.analysis, request, result.plan, result.loopAudio,
                                 result.warnings, &renderError, progress, &result.variations, cancel,
                                 &result.arrangements, &result.arrangementAudio))
    {
        result.ok = false;
        result.error = renderError;
        report (progress, EngineStage::Failed, 0.0f, renderError);
        return result;
    }

    result.renderMs = elapsedMs (renderStart);

    if (cancel != nullptr && cancel->load())
    {
        result.ok = false;
        result.error = "cancelled";
        return result;
    }

    report (progress, EngineStage::Done, 1.0f, "loop ready");
    return result;
}

} // namespace vortex::engine