#include "Core/WavIo.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>

namespace vortex::io
{

namespace
{

constexpr uint16_t kFormatPcm = 1;
constexpr uint16_t kFormatFloat = 3;
constexpr uint16_t kFormatExtensible = 0xFFFE;

void putU16 (std::vector<uint8_t>& out, uint16_t v)
{
    out.push_back (static_cast<uint8_t> (v & 0xFF));
    out.push_back (static_cast<uint8_t> ((v >> 8) & 0xFF));
}

void putU32 (std::vector<uint8_t>& out, uint32_t v)
{
    putU16 (out, static_cast<uint16_t> (v & 0xFFFF));
    putU16 (out, static_cast<uint16_t> ((v >> 16) & 0xFFFF));
}

void putF32 (std::vector<uint8_t>& out, float v)
{
    uint32_t bits = 0;
    std::memcpy (&bits, &v, sizeof (bits));
    putU32 (out, bits);
}

void putTag (std::vector<uint8_t>& out, const char* tag)
{
    out.insert (out.end(), tag, tag + 4);
}

void patchU32 (std::vector<uint8_t>& out, size_t offset, uint32_t v)
{
    out[offset + 0] = static_cast<uint8_t> (v & 0xFF);
    out[offset + 1] = static_cast<uint8_t> ((v >> 8) & 0xFF);
    out[offset + 2] = static_cast<uint8_t> ((v >> 16) & 0xFF);
    out[offset + 3] = static_cast<uint8_t> ((v >> 24) & 0xFF);
}

uint16_t readU16 (const uint8_t* p)
{
    return static_cast<uint16_t> (p[0] | (p[1] << 8));
}

uint32_t readU32 (const uint8_t* p)
{
    return static_cast<uint32_t> (p[0]) | (static_cast<uint32_t> (p[1]) << 8)
         | (static_cast<uint32_t> (p[2]) << 16) | (static_cast<uint32_t> (p[3]) << 24);
}

bool hasTag (const uint8_t* p, const char* tag)
{
    return std::memcmp (p, tag, 4) == 0;
}

void appendAcidChunk (std::vector<uint8_t>& out, const WavMetadata& meta)
{
    putTag (out, "acid");
    putU32 (out, 24);

    uint16_t flags = 0;

    if (meta.oneShot)
        flags |= 0x0001;
    else
        flags |= 0x0002; // looped

    if (meta.rootNote >= 0 && meta.rootNote <= 127)
        flags |= 0x0004;

    if (meta.tempoBpm > 0.0)
        flags |= 0x0008;

    putU32 (out, flags);        // ACID flags are a DWORD: bit 0 one-shot, bit 1 looped
    putU16 (out, static_cast<uint16_t> (std::clamp (meta.rootNote, 0, 127)));
    putU16 (out, 0);            // unknown1
    putF32 (out, 0.0f);         // unknown2
    putU32 (out, static_cast<uint32_t> (std::max (0, meta.numBeats)));
    putU16 (out, static_cast<uint16_t> (std::max (1, meta.meterDenominator)));
    putU16 (out, static_cast<uint16_t> (std::max (1, meta.meterNumerator)));
    putF32 (out, static_cast<float> (std::max (0.0, meta.tempoBpm)));
}

uint32_t encodePcm24 (float sample)
{
    const auto clamped = std::clamp (sample, -1.0f, 1.0f);
    const auto scaled = static_cast<int32_t> (std::lround (static_cast<double> (clamped) * 8388607.0));

    // Two's complement, 24-bit little endian.
    const auto bits = static_cast<uint32_t> (scaled) & 0xFFFFFFu;
    return bits;
}

bool writeWav (const std::string& path,
               const AudioClip& clip,
               int bitsPerSample,
               bool floatFormat,
               const WavMetadata& meta,
               std::string* error)
{
    auto fail = [error] (const std::string& message)
    {
        if (error != nullptr)
            *error = message;

        return false;
    };

    if (clip.isEmpty())
        return fail ("clip is empty");

    if (clip.sampleRate <= 0.0)
        return fail ("clip has no valid sample rate");

    if (bitsPerSample != 16 && bitsPerSample != 24 && bitsPerSample != 32)
        return fail ("unsupported bit depth");

    const int channels = clip.numChannels();
    const auto frames = clip.numFrames();
    const int bytesPerSample = bitsPerSample / 8;
    const uint32_t dataBytes = static_cast<uint32_t> (frames * channels * bytesPerSample);

    std::vector<uint8_t> out;
    out.reserve (static_cast<size_t> (dataBytes) + 128);

    putTag (out, "RIFF");
    const auto riffSizeOffset = out.size();
    putU32 (out, 0); // patched later
    putTag (out, "WAVE");

    putTag (out, "fmt ");
    putU32 (out, 16);
    putU16 (out, floatFormat ? kFormatFloat : kFormatPcm);
    putU16 (out, static_cast<uint16_t> (channels));
    putU32 (out, static_cast<uint32_t> (std::lround (clip.sampleRate)));
    putU32 (out, static_cast<uint32_t> (std::lround (clip.sampleRate)) * static_cast<uint32_t> (channels * bytesPerSample));
    putU16 (out, static_cast<uint16_t> (channels * bytesPerSample));
    putU16 (out, static_cast<uint16_t> (bitsPerSample));

    if (meta.hasLoopInfo)
        appendAcidChunk (out, meta);

    putTag (out, "data");
    putU32 (out, dataBytes);

    for (int64_t frame = 0; frame < frames; ++frame)
    {
        for (int ch = 0; ch < channels; ++ch)
        {
            const auto s = clip.sample (ch, frame);

            if (floatFormat)
            {
                putF32 (out, s);
            }
            else if (bitsPerSample == 16)
            {
                const auto clamped = std::clamp (s, -1.0f, 1.0f);
                putU16 (out, static_cast<uint16_t> (static_cast<int32_t> (std::lround (static_cast<double> (clamped) * 32767.0))));
            }
            else
            {
                const auto bits = encodePcm24 (s);
                out.push_back (static_cast<uint8_t> (bits & 0xFF));
                out.push_back (static_cast<uint8_t> ((bits >> 8) & 0xFF));
                out.push_back (static_cast<uint8_t> ((bits >> 16) & 0xFF));
            }
        }
    }

    patchU32 (out, riffSizeOffset, static_cast<uint32_t> (out.size() - 8));

    std::ofstream stream (path, std::ios::binary | std::ios::trunc);

    if (! stream.is_open())
        return fail ("could not open file for writing: " + path);

    stream.write (reinterpret_cast<const char*> (out.data()), static_cast<std::streamsize> (out.size()));

    if (! stream.good())
        return fail ("write failed: " + path);

    return true;
}

} // namespace

bool readWavFile (const std::string& path, AudioClip& destination, WavInfo* info, std::string* error)
{
    auto fail = [error] (const std::string& message)
    {
        if (error != nullptr)
            *error = message;

        return false;
    };

    std::ifstream stream (path, std::ios::binary);

    if (! stream.is_open())
        return fail ("could not open file: " + path);

    std::vector<uint8_t> bytes ((std::istreambuf_iterator<char> (stream)), std::istreambuf_iterator<char>());

    if (bytes.size() < 44 || ! hasTag (bytes.data(), "RIFF") || ! hasTag (bytes.data() + 8, "WAVE"))
        return fail ("not a RIFF/WAVE file: " + path);

    uint16_t format = 0, channels = 0, bits = 0, blockAlign = 0;
    uint32_t sampleRate = 0;
    bool haveFmt = false;

    const uint8_t* data = nullptr;
    uint32_t dataBytes = 0;
    WavMetadata meta;

    size_t pos = 12;

    while (pos + 8 <= bytes.size())
    {
        const auto* chunkId = bytes.data() + pos;
        const auto chunkSize = readU32 (bytes.data() + pos + 4);
        const auto body = pos + 8;

        if (body + chunkSize > bytes.size())
            break; // truncated chunk: stop at the last well-formed one

        if (hasTag (chunkId, "fmt ") && chunkSize >= 16)
        {
            format = readU16 (bytes.data() + body);
            channels = readU16 (bytes.data() + body + 2);
            sampleRate = readU32 (bytes.data() + body + 4);
            blockAlign = readU16 (bytes.data() + body + 12);
            bits = readU16 (bytes.data() + body + 14);

            if (format == kFormatExtensible && chunkSize >= 26)
                format = readU16 (bytes.data() + body + 24); // first two bytes of the sub-format GUID

            haveFmt = true;
        }
        else if (hasTag (chunkId, "acid") && chunkSize >= 24)
        {
            const auto* p = bytes.data() + body;
            const auto flags = readU32 (p);
            float tempo = 0.0f;
            std::memcpy (&tempo, p + 20, sizeof (tempo));

            meta.hasLoopInfo = true;
            meta.oneShot = (flags & 0x0001u) != 0;
            meta.rootNote = (flags & 0x0004u) != 0 ? static_cast<int> (readU16 (p + 4)) : -1;
            meta.numBeats = static_cast<int> (readU32 (p + 12));
            meta.meterDenominator = static_cast<int> (readU16 (p + 16));
            meta.meterNumerator = static_cast<int> (readU16 (p + 18));
            meta.tempoBpm = static_cast<double> (tempo);
        }
        else if (hasTag (chunkId, "data"))
        {
            data = bytes.data() + body;
            dataBytes = chunkSize;
        }

        pos = body + chunkSize + (chunkSize & 1u); // chunks are word aligned
    }

    if (! haveFmt)
        return fail ("missing fmt chunk: " + path);

    if (data == nullptr)
        return fail ("missing data chunk: " + path);

    if (channels == 0 || sampleRate == 0)
        return fail ("invalid channel count or sample rate");

    if (format != kFormatPcm && format != kFormatFloat)
        return fail ("unsupported WAV encoding (only PCM and IEEE float)");

    if (bits != 8 && bits != 16 && bits != 24 && bits != 32)
        return fail ("unsupported bit depth");

    const int bytesPerSample = bits / 8;
    const int minimumBlockAlign = static_cast<int> (channels) * bytesPerSample;

    // A malformed header with a too-small blockAlign would make the per-channel
    // offsets walk outside the data chunk.
    if (blockAlign != 0 && blockAlign < minimumBlockAlign)
        return fail ("invalid WAV block alignment");

    const auto frameStride = static_cast<uint32_t> (blockAlign > 0 ? blockAlign : minimumBlockAlign);
    const auto totalFrames = static_cast<int64_t> (dataBytes / frameStride);

    destination = AudioClip::silent (channels, totalFrames, static_cast<double> (sampleRate));

    for (int64_t frame = 0; frame < totalFrames; ++frame)
    {
        for (int ch = 0; ch < channels; ++ch)
        {
            const auto offset = static_cast<size_t> (frame) * static_cast<size_t> (frameStride)
                              + static_cast<size_t> (ch * bytesPerSample);
            const auto* p = data + offset;
            float value = 0.0f;

            if (format == kFormatFloat)
            {
                if (bits == 32)
                {
                    uint32_t raw = readU32 (p);
                    std::memcpy (&value, &raw, sizeof (value));
                }
                else
                {
                    return fail ("64-bit float WAV is not supported");
                }
            }
            else if (bits == 8)
            {
                value = (static_cast<float> (p[0]) - 128.0f) / 128.0f;
            }
            else if (bits == 16)
            {
                const auto raw = static_cast<int16_t> (readU16 (p));
                value = static_cast<float> (raw) / 32768.0f;
            }
            else if (bits == 24)
            {
                auto raw = static_cast<int32_t> (static_cast<uint32_t> (p[0])
                                                 | (static_cast<uint32_t> (p[1]) << 8)
                                                 | (static_cast<uint32_t> (p[2]) << 16));

                if ((raw & 0x800000) != 0)
                    raw |= ~0xFFFFFF; // sign extend

                value = static_cast<float> (raw) / 8388608.0f;
            }
            else
            {
                const auto raw = static_cast<int32_t> (readU32 (p));
                value = static_cast<float> (static_cast<double> (raw) / 2147483648.0);
            }

            destination.getWrite (ch)[static_cast<size_t> (frame)] = value;
        }
    }

    if (info != nullptr)
    {
        info->numChannels = channels;
        info->bitsPerSample = bits;
        info->sampleRate = static_cast<int> (sampleRate);
        info->frames = totalFrames;
        info->isFloat = format == kFormatFloat;
        info->hasAcidChunk = meta.hasLoopInfo;
        info->metadata = meta;
    }

    return true;
}

bool writeWav24File (const std::string& path, const AudioClip& clip, const WavMetadata& metadata, std::string* error)
{
    return writeWav (path, clip, 24, false, metadata, error);
}

bool writeWavFloatFile (const std::string& path, const AudioClip& clip, const WavMetadata& metadata, std::string* error)
{
    return writeWav (path, clip, 32, true, metadata, error);
}

bool writeWav16File (const std::string& path, const AudioClip& clip, const WavMetadata& metadata, std::string* error)
{
    return writeWav (path, clip, 16, false, metadata, error);
}

} // namespace vortex::io