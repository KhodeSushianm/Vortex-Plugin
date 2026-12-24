#pragma once

#include "Core/AudioClip.h"

#include <atomic>
#include <string>
#include <vector>

namespace vortex::fx
{

/** Offline effects that run on a finished loop, in chain order. */
enum class FxKind
{
    LowPass,
    HighPass,
    Drive,
    Chorus,
    Delay,
    Reverb,
    Gate,
    Stutter,
    Halftime,
    Resample,
    Movement,
    Filter,
    TapeStop,
    Freeze
};

const char* fxName (FxKind kind);        // "Low Pass"
const char* fxShortName (FxKind kind);   // "LP"
const char* fxKindKey (FxKind kind);     // "lowpass", for session state
std::vector<FxKind> allFxKinds();
bool fxKindFromKey (const std::string& key, FxKind& kind);

/** Number of mode variants an effect offers (at least one). */
int fxVariantCount (FxKind kind);
const char* fxVariantName (FxKind kind, int variant);

inline constexpr int kMaxSlots = 8;
inline constexpr int kMinAmount = 0;
inline constexpr int kMaxAmount = 100;
inline constexpr int kMinTone = 0;
inline constexpr int kMaxTone = 100;

/** One rack slot. `amount` is 0..100 and means depth, mix or cutoff, per effect.
    `tone` is a 0..100 post-effect low-pass; 100 is fully open (no filter). */
struct FxSlot
{
    FxKind kind = FxKind::LowPass;
    int amount = 50;
    int variant = 0;          // effect mode, see fxVariantName()
    bool enabled = false;
    int tone = kMaxTone;      // 100 = bypass the per-slot tone filter
};

/** The rack: 0..kMaxSlots slots, processed from front to back. */
struct FxChain
{
    std::vector<FxSlot> slots;
};

/** Eight empty slots: every slot is off until the user turns it on. */
std::vector<FxSlot> defaultChain();

/** A named, ready-to-use rack. */
struct FxPreset
{
    std::string name;
    std::vector<FxSlot> slots;
};

/** Built-in racks: 200+ chains across the full effect set, starting with Off. */
std::vector<FxPreset> fxPresets();

/** The slots of a preset, or the default chain when `index` is out of range. */
std::vector<FxSlot> fxPresetSlots (int index);

/** Global processing around the rack, matching the FX page controls. */
struct FxMasterSettings
{
    double highPassHz = 20.0;    // master filter, 24 dB/oct
    double lowPassHz = 20000.0;
    bool bypassAll = false;      // skip every rack slot and the master filter
    bool fxOnly = false;         // output only the wet difference (no dry loop)
    bool includeTail = false;    // let delays/reverbs ring into a silent tail
    double tailSeconds = 2.0;    // tail length when includeTail is on
    int mixPercent = 100;        // 0..100, scales every enabled slot's depth
};

/** Rack + master filter. `processChain` is the dry-only fast path used by tests. */
bool processRack (const AudioClip& input,
                  const FxChain& chain,
                  double bpm,
                  const FxMasterSettings& settings,
                  AudioClip& output,
                  std::string* error = nullptr,
                  const std::atomic<bool>* cancel = nullptr);

bool validateChain (const FxChain& chain, std::string* error = nullptr);
bool anyEnabled (const FxChain& chain);

/**
    Runs every enabled slot of `chain` over `input`, in order, and returns a
    clip with the same length, channel count and sample rate. Disabled slots
    are skipped. The input is never modified.
*/
bool processChain (const AudioClip& input,
                   const FxChain& chain,
                   double bpm,
                   AudioClip& output,
                   std::string* error = nullptr,
                   const std::atomic<bool>* cancel = nullptr);

} // namespace vortex::fx
