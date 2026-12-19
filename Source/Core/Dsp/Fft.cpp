#include "Core/Dsp/Fft.h"

#include <algorithm>
#include <cmath>

namespace vortex::dsp
{

namespace
{
constexpr double kPi = 3.14159265358979323846;
}

Fft::Fft (int size)
    : n (isPowerOfTwo (size) && size >= 8 ? size : 0)
{
    if (n == 0)
        return;

    levels = 0;

    while ((1 << levels) < n)
        ++levels;

    cosTable.resize (static_cast<size_t> (n / 2));
    sinTable.resize (static_cast<size_t> (n / 2));

    for (int i = 0; i < n / 2; ++i)
    {
        const auto angle = 2.0 * kPi * static_cast<double> (i) / static_cast<double> (n);
        cosTable[static_cast<size_t> (i)] = static_cast<float> (std::cos (angle));
        sinTable[static_cast<size_t> (i)] = static_cast<float> (-std::sin (angle));
    }

    bitReversed.resize (static_cast<size_t> (n));

    for (int i = 0; i < n; ++i)
    {
        int reversed = 0;

        for (int bit = 0; bit < levels; ++bit)
            if ((i & (1 << bit)) != 0)
                reversed |= 1 << (levels - 1 - bit);

        bitReversed[static_cast<size_t> (i)] = reversed;
    }
}

bool Fft::isPowerOfTwo (int value) noexcept
{
    return value > 0 && (value & (value - 1)) == 0;
}

void Fft::forward (float* re, float* im) const
{
    if (n == 0)
        return;

    for (int i = 0; i < n; ++i)
    {
        const auto j = bitReversed[static_cast<size_t> (i)];

        if (j > i)
        {
            std::swap (re[i], re[j]);
            std::swap (im[i], im[j]);
        }
    }

    for (int size = 2; size <= n; size <<= 1)
    {
        const auto halfSize = size / 2;
        const auto tableStep = n / size;

        for (int start = 0; start < n; start += size)
        {
            for (int k = 0; k < halfSize; ++k)
            {
                const auto tableIndex = static_cast<size_t> (k * tableStep);
                const auto wr = cosTable[tableIndex];
                const auto wi = sinTable[tableIndex];

                const auto evenIndex = start + k;
                const auto oddIndex = evenIndex + halfSize;

                const auto tr = wr * re[oddIndex] - wi * im[oddIndex];
                const auto ti = wr * im[oddIndex] + wi * re[oddIndex];

                re[oddIndex] = re[evenIndex] - tr;
                im[oddIndex] = im[evenIndex] - ti;
                re[evenIndex] += tr;
                im[evenIndex] += ti;
            }
        }
    }
}

void Fft::inverse (float* re, float* im) const
{
    if (n == 0)
        return;

    // conj -> forward -> conj -> scale
    for (int i = 0; i < n; ++i)
        im[i] = -im[i];

    forward (re, im);

    const auto scale = 1.0f / static_cast<float> (n);

    for (int i = 0; i < n; ++i)
    {
        re[i] *= scale;
        im[i] = -im[i] * scale;
    }
}

std::vector<float> hannWindow (int n)
{
    std::vector<float> window (static_cast<size_t> (std::max (0, n)), 1.0f);

    if (n <= 1)
        return window;

    for (int i = 0; i < n; ++i)
    {
        const auto x = 2.0 * kPi * static_cast<double> (i) / static_cast<double> (n);
        window[static_cast<size_t> (i)] = static_cast<float> (0.5 - 0.5 * std::cos (x));
    }

    return window;
}

void magnitudeSpectrum (const Fft& fft,
                        const float* frame,
                        const std::vector<float>* window,
                        std::vector<float>& magnitudes)
{
    const auto n = fft.size();
    const auto bins = n / 2 + 1;

    magnitudes.assign (static_cast<size_t> (std::max (0, bins)), 0.0f);

    if (! fft.isValid() || frame == nullptr)
        return;

    std::vector<float> re (static_cast<size_t> (n));
    std::vector<float> im (static_cast<size_t> (n), 0.0f);

    const bool useWindow = window != nullptr && static_cast<int> (window->size()) == n;

    for (int i = 0; i < n; ++i)
        re[static_cast<size_t> (i)] = useWindow ? frame[i] * (*window)[static_cast<size_t> (i)] : frame[i];

    fft.forward (re.data(), im.data());

    for (int bin = 0; bin < bins; ++bin)
        magnitudes[static_cast<size_t> (bin)] = std::sqrt (re[static_cast<size_t> (bin)] * re[static_cast<size_t> (bin)]
                                                           + im[static_cast<size_t> (bin)] * im[static_cast<size_t> (bin)]);
}

} // namespace vortex::dsp