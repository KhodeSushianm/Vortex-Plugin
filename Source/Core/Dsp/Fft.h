#pragma once

#include <vector>

namespace vortex::dsp
{

/**
    Small, dependency-free iterative radix-2 FFT.

    The analysis code only needs forward transforms of real, windowed frames, so
    a scalar in-place implementation is enough and keeps the core buildable
    without JUCE (see Tests/CoreTests.cpp, which cross-checks it against a naive
    DFT).
*/
class Fft
{
public:
    /** @param size  transform size, must be a power of two and >= 8 */
    explicit Fft (int size);

    int size() const noexcept { return n; }
    bool isValid() const noexcept { return n >= 8; }

    /** In-place complex forward transform (no scaling). */
    void forward (float* re, float* im) const;

    /** In-place complex inverse transform, scaled by 1/N. */
    void inverse (float* re, float* im) const;

    static bool isPowerOfTwo (int value) noexcept;

private:
    int n = 0;
    int levels = 0;
    std::vector<float> cosTable, sinTable;
    std::vector<int> bitReversed;
};

/** Periodic Hann window of `n` samples (analysis-friendly, sums to ~0.5). */
std::vector<float> hannWindow (int n);

/**
    Magnitude spectrum of a real frame.

    @param fft        transform to use; `frame` must hold fft.size() samples
    @param frame      input samples (windowed by the caller, or by `window`)
    @param window     optional window of fft.size() samples
    @param magnitudes output, resized to size/2 + 1
*/
void magnitudeSpectrum (const Fft& fft,
                        const float* frame,
                        const std::vector<float>* window,
                        std::vector<float>& magnitudes);

} // namespace vortex::dsp