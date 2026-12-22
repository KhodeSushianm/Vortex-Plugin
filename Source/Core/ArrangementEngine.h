#pragma once

#include "Core/Analysis/SliceFeatureExtractor.h"
#include "Core/TimeMap.h"

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace vortex::arrangement
{

enum class ArrangementKind
{
    FaithfulFlow,
    EnergyArc,
    BrokenGroove,
    BreakdownReturn
};

const char* arrangementName (ArrangementKind kind);

struct ArrangementEvent
{
    int sourceSlice = -1;
    int destinationBar = 0;
    int destinationSlice = 0;
    bool rest = false;
};

struct IntelligentArrangement
{
    ArrangementKind kind = ArrangementKind::FaithfulFlow;
    std::string name;
    std::uint32_t seed = 1;
    int bars = 0;
    std::vector<ArrangementEvent> events;
    double fidelityScore = 1.0;
    double structuralChange = 0.0;
};

struct ArrangementRequest
{
    int bars = 8;
    float creativity = 0.55f; // 0 = conservative, 1 = aggressive
    float fidelity = 0.75f;   // 0 = freer rearrangement, 1 = preserve source order
    std::uint32_t seed = 1;
};

/**
    Generates four deterministic, feature-aware event maps over the existing
    loop slices. This stage plans structure only; audio rendering and DSP remain
    in the renderer/DSP stages. No new notes or source material are synthesized.
*/
bool generateIntelligentArrangements (const loop::LoopPlan& plan,
                                      const std::vector<analysis::SliceFeatures>& features,
                                      const ArrangementRequest& request,
                                      std::vector<IntelligentArrangement>& output,
                                      std::string* error = nullptr,
                                      const std::atomic<bool>* cancel = nullptr);

/** Renders an event map over an existing loop, resampling source slices to the destination grid. */
bool renderIntelligentArrangementAudio (const AudioClip& sourceLoop,
                                        const loop::LoopPlan& plan,
                                        const IntelligentArrangement& arrangement,
                                        AudioClip& output,
                                        std::string* error = nullptr,
                                        const std::atomic<bool>* cancel = nullptr);

} // namespace vortex::arrangement
