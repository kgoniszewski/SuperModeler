// SPDX-License-Identifier: GPL-3.0-only
#include "sm/dsp/Oversampler.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <numbers>

namespace sm::dsp
{

namespace
{
constexpr int halfBandTaps = 63; // 4k+3: every other tap except the centre is zero

double besselI0(double x)
{
    double sum = 1.0, term = 1.0;
    for (int k = 1; k < 50; ++k)
    {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum += term;
        if (term < 1e-12 * sum)
            break;
    }
    return sum;
}

/** Kaiser-windowed half-band low-pass, cutoff at a quarter of the (high) sample rate. */
std::vector<double> designHalfBand(int numTaps, double beta)
{
    std::vector<double> h(static_cast<size_t>(numTaps));
    const int centre = (numTaps - 1) / 2;
    double sum = 0.0;
    for (int n = 0; n < numTaps; ++n)
    {
        const int k = n - centre;
        const double sinc = k == 0 ? 0.5 : std::sin(std::numbers::pi * k / 2.0) / (std::numbers::pi * k);
        const double r = 2.0 * n / (numTaps - 1) - 1.0;
        const double window = besselI0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / besselI0(beta);
        h[static_cast<size_t>(n)] = sinc * window;
        sum += h[static_cast<size_t>(n)];
    }
    for (auto& v : h)
        v /= sum; // unity DC gain
    return h;
}
} // namespace

/*
 * Half-band structure: with the centre tap at index c = (N - 1) / 2, every tap at an even distance
 * from the centre is zero, except the centre itself (0.5 after normalisation). So:
 *   - upsampling: the even output phase is a 32-tap FIR, the odd phase is just a delayed input;
 *   - downsampling: 16 symmetric pairs plus the centre tap per output sample.
 * Histories are stored twice in a row (at i and i + length) so every window is contiguous.
 */
struct Oversampler::Stage
{
    std::vector<double> upTaps;   // even-phase taps, oldest sample first
    std::vector<double> pairTaps; // non-zero taps h[0], h[2], ..., h[c - 1]
    double centre = 0.5;
    std::vector<double> upHistory;   // 2 x upLength
    std::vector<double> downHistory; // 2 x halfBandTaps
    std::vector<float> buffer;       // output of this stage's upsampler (high rate)
    int upPos = 0;
    int downPos = 0;

    void reset()
    {
        std::fill(upHistory.begin(), upHistory.end(), 0.0);
        std::fill(downHistory.begin(), downHistory.end(), 0.0);
        upPos = downPos = 0;
    }
};

Oversampler::Oversampler() = default;
Oversampler::~Oversampler() = default;
Oversampler::Oversampler(Oversampler&&) noexcept = default;
Oversampler& Oversampler::operator=(Oversampler&&) noexcept = default;

void Oversampler::prepare(int stages, int maxBlockSize)
{
    assert(stages >= 0 && stages <= 4);
    numStages = stages;
    stagesData.clear();

    const auto taps = designHalfBand(halfBandTaps, 9.0);
    for (int s = 0; s < stages; ++s)
    {
        auto stage = std::make_unique<Stage>();
        constexpr int upLength = halfBandTaps / 2 + 1;
        constexpr int centre = (halfBandTaps - 1) / 2;
        // Even phase: output = sum_m h[2m] * x[newest - m]; stored for a window ordered oldest first.
        stage->upTaps.resize(upLength);
        for (int m = 0; m < upLength; ++m)
            stage->upTaps[static_cast<size_t>(upLength - 1 - m)] = taps[static_cast<size_t>(2 * m)];
        for (int j = 0; j < centre; j += 2)
            stage->pairTaps.push_back(taps[static_cast<size_t>(j)]);
        stage->centre = taps[static_cast<size_t>(centre)];
        stage->upHistory.assign(2 * static_cast<size_t>(upLength), 0.0);
        stage->downHistory.assign(2 * static_cast<size_t>(halfBandTaps), 0.0);
        stage->buffer.assign(static_cast<size_t>(maxBlockSize) << (s + 1), 0.0f);
        stagesData.push_back(std::move(stage));
    }
}

void Oversampler::reset() noexcept
{
    for (auto& s : stagesData)
        s->reset();
}

double Oversampler::getLatencyInSamples() const noexcept
{
    double latency = 0.0;
    for (int s = 0; s < numStages; ++s)
        latency += static_cast<double>(halfBandTaps - 1) / static_cast<double>(1 << (s + 1));
    return latency;
}

float* Oversampler::upsample(const float* input, int numSamples) noexcept
{
    constexpr int upLength = halfBandTaps / 2 + 1;
    constexpr int oddDelay = (halfBandTaps - 1) / 4; // the centre tap's position in the even taps
    const float* in = input;
    int n = numSamples;

    for (auto& stagePtr : stagesData)
    {
        Stage& st = *stagePtr;
        const double* taps = st.upTaps.data();
        const double oddGain = 2.0 * st.centre;

        for (int i = 0; i < n; ++i)
        {
            st.upPos = st.upPos + 1 == upLength ? 0 : st.upPos + 1;
            st.upHistory[static_cast<size_t>(st.upPos)] = in[i];
            st.upHistory[static_cast<size_t>(st.upPos + upLength)] = in[i];
            const double* window = st.upHistory.data() + st.upPos + 1; // oldest first, newest last

            double even = 0.0;
            for (int m = 0; m < upLength; ++m)
                even += taps[m] * window[m];
            st.buffer[static_cast<size_t>(2 * i)] = static_cast<float>(2.0 * even);
            st.buffer[static_cast<size_t>(2 * i + 1)] = static_cast<float>(oddGain * window[upLength - 1 - oddDelay]);
        }

        in = st.buffer.data();
        n *= 2;
    }

    return const_cast<float*>(in);
}

void Oversampler::downsample(const float* oversampled, float* output, int numSamples) noexcept
{
    if (numStages == 0)
    {
        std::copy(oversampled, oversampled + numSamples, output);
        return;
    }

    constexpr int centre = (halfBandTaps - 1) / 2;
    const float* in = oversampled;
    for (int s = numStages - 1; s >= 0; --s)
    {
        Stage& st = *stagesData[static_cast<size_t>(s)];
        const double* pairs = st.pairTaps.data();
        const int numPairs = static_cast<int>(st.pairTaps.size());
        const int outCount = numSamples << s;
        float* out = s == 0 ? output : stagesData[static_cast<size_t>(s - 1)]->buffer.data();

        for (int i = 0; i < outCount; ++i)
        {
            for (int p = 0; p < 2; ++p)
            {
                st.downPos = st.downPos + 1 == halfBandTaps ? 0 : st.downPos + 1;
                st.downHistory[static_cast<size_t>(st.downPos)] = in[2 * i + p];
                st.downHistory[static_cast<size_t>(st.downPos + halfBandTaps)] = in[2 * i + p];
            }
            const double* w = st.downHistory.data() + st.downPos + 1; // oldest first, newest last

            // h is symmetric: h[j] * x[newest - j] pairs with h[N - 1 - j].
            double acc = st.centre * w[centre];
            for (int k = 0; k < numPairs; ++k)
            {
                const int j = 2 * k;
                acc += pairs[k] * (w[halfBandTaps - 1 - j] + w[j]);
            }
            out[i] = static_cast<float>(acc);
        }
        in = out;
    }
}

} // namespace sm::dsp
