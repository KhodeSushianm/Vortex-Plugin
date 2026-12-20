#include "Core/LoopExporter.h"
#include "Core/Arrangement.h"
#include "Core/LoopRenderer.h"
#include "Core/WavIo.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <system_error>

namespace vortex::io
{

namespace
{

std::string formatBpm (double bpm)
{
    const auto rounded = std::round (bpm * 10.0) / 10.0;

    if (std::abs (rounded - std::round (rounded)) < 1.0e-6)
        return std::to_string (static_cast<int> (std::lround (rounded)));

    auto text = std::to_string (rounded);
    text.erase (text.find_last_not_of ('0') + 1);

    if (! text.empty() && text.back() == '.')
        text.pop_back();

    return text;
}

std::string keySuffix (int keyRoot, bool minor, double confidence)
{
    if (keyRoot < 0 || keyRoot > 11 || confidence < 0.2)
        return {};

    static const char* const names[12] { "C", "Cs", "D", "Ds", "E", "F", "Fs", "G", "Gs", "A", "As", "B" };

    std::string suffix = std::string ("_") + names[keyRoot];
    suffix += minor ? "min" : "maj";
    return suffix;
}

std::filesystem::path uniquePath (const std::filesystem::path& path)
{
    if (! std::filesystem::exists (path))
        return path;

    const auto stem = path.stem().string();
    const auto extension = path.extension().string();
    const auto parent = path.parent_path();

    for (int index = 2; index < 1000; ++index)
    {
        auto candidate = parent / (stem + " (" + std::to_string (index) + ")" + extension);

        if (! std::filesystem::exists (candidate))
            return candidate;
    }

    return path;
}

} // namespace

std::string sanitiseBaseName (const std::string& name)
{
    std::string out;
    out.reserve (name.size());

    for (const auto c : name)
    {
        const auto isBad = c == '/' || c == '\\' || c == ':' || c == '*' || c == '?'
                        || c == '"' || c == '<' || c == '>' || c == '|' || static_cast<unsigned char> (c) < 32;

        out.push_back (isBad ? '_' : c);
    }

    // Collapse leading/trailing whitespace and trailing dots (Windows dislikes trailing dots).
    const auto first = out.find_first_not_of (" \t");
    const auto last = out.find_last_not_of (" \t.");

    if (first == std::string::npos || last == std::string::npos || last < first)
        return "Vortex Loop";

    out = out.substr (first, last - first + 1);

    // Truncation can expose new trailing spaces or dots; strip them again so
    // the exported file name stays valid on Windows.
    constexpr size_t maxLength = 96;

    if (out.size() > maxLength)
    {
        out.resize (maxLength);

        while (! out.empty() && (out.back() == ' ' || out.back() == '\t' || out.back() == '.'))
            out.pop_back();
    }

    return out.empty() ? "Vortex Loop" : out;
}

std::string buildLoopFileName (const std::string& baseName,
                               double bpm,
                               int keyRoot,
                               bool minor,
                               int bars,
                               const std::string& variantSuffix)
{
    auto name = sanitiseBaseName (baseName);
    name += "_" + formatBpm (bpm) + "bpm";
    name += "_" + std::to_string (bars) + "bar";
    name += keySuffix (keyRoot, minor, 1.0);

    if (! variantSuffix.empty())
        name += "_" + sanitiseBaseName (variantSuffix);

    name += ".wav";
    return name;
}

bool exportLoop (const AudioClip& loop,
                 const loop::LoopPlan& plan,
                 const analysis::KeyResult& key,
                 const ExportSettings& settings,
                 ExportResult& result,
                 std::string* error)
{
    auto fail = [error] (const std::string& message)
    {
        if (error != nullptr)
            *error = message;

        return false;
    };

    if (loop.isEmpty())
        return fail ("nothing to export: the rendered loop is empty");

    if (! plan.valid || plan.bars <= 0)
        return fail ("nothing to export: invalid loop plan");

    if (settings.directory.empty())
        return fail ("no export directory set");

    std::error_code ec;
    std::filesystem::create_directories (settings.directory, ec);

    if (ec)
        return fail ("could not create export folder: " + ec.message());

    const auto root = std::filesystem::path (settings.directory);
    const auto base = sanitiseBaseName (settings.baseName);

    const auto targetRoot = key.valid && key.root >= 0 && key.root <= 11
                                ? arrangement::transposedKeyRoot (key.root, plan.pitchSemitones)
                                : -1;

    WavMetadata metadata;
    metadata.hasLoopInfo = true;
    metadata.tempoBpm = plan.targetBpm;
    metadata.numBeats = plan.bars * plan.beatsPerBar;
    metadata.meterNumerator = plan.beatsPerBar;
    metadata.meterDenominator = 4;
    metadata.rootNote = targetRoot >= 0
                            ? arrangement::transposedRootMidiNote (key.root, plan.pitchSemitones)
                            : -1;

    const auto fileName = buildLoopFileName (base, plan.targetBpm, targetRoot, key.minor, plan.bars,
                                             settings.variantSuffix);
    const auto loopPath = uniquePath (root / fileName);

    std::string writeError;

    if (! writeWav24File (loopPath.string(), loop, metadata, &writeError))
        return fail ("could not write loop: " + writeError);

    result.loopPath = loopPath.string();
    result.sliceCount = plan.sliceCount;

    if (! settings.writeSlices)
        return true;

    const auto sliceDir = root / (base + "_" + formatBpm (plan.targetBpm) + "bpm_slices");
    std::filesystem::create_directories (sliceDir, ec);

    if (ec)
        return fail ("could not create slice folder: " + ec.message());

    const auto digits = plan.sliceCount > 99 ? 3 : 2;

    for (int index = 0; index < plan.sliceCount; ++index)
    {
        const auto slice = loop::extractSlice (loop, plan, index);

        if (slice.isEmpty())
            continue;

        auto sliceName = "slice_" + std::to_string (index + 1);

        while (static_cast<int> (sliceName.size()) < digits + 6)
            sliceName.insert (6, "0");

        const auto slicePath = sliceDir / (sliceName + ".wav");

        WavMetadata sliceMeta;
        sliceMeta.hasLoopInfo = true;
        sliceMeta.oneShot = true;
        sliceMeta.tempoBpm = plan.targetBpm;
        sliceMeta.numBeats = 0;
        sliceMeta.meterNumerator = plan.beatsPerBar;
        sliceMeta.meterDenominator = 4;
        sliceMeta.rootNote = metadata.rootNote;

        if (! writeWav24File (slicePath.string(), slice, sliceMeta, &writeError))
            return fail ("could not write slice " + std::to_string (index + 1) + ": " + writeError);

        result.slicePaths.push_back (slicePath.string());
    }

    return true;
}

} // namespace vortex::io