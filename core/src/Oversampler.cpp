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

struct Oversampler::Stage
{
    std::vector<double> taps;
    std::vector<double> upHistory;   // input samples at the low rate
    std::vector<double> downHistory; // input samples at the high rate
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
        stage->taps = taps;
        stage->upHistory.assign(static_cast<size_t>(halfBandTaps / 2 + 1), 0.0);
        stage->downHistory.assign(static_cast<size_t>(halfBandTaps), 0.0);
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
    const float* in = input;
    int n = numSamples;

    for (auto& stagePtr : stagesData)
    {
        Stage& st = *stagePtr;
        const auto& h = st.taps;
        const int histLen = static_cast<int>(st.upHistory.size());

        for (int i = 0; i < n; ++i)
        {
            st.upPos = (st.upPos + 1) % histLen;
            st.upHistory[static_cast<size_t>(st.upPos)] = in[i];

            // Even output phase uses even taps, odd phase odd taps; gain 2 restores the level.
            double even = 0.0, odd = 0.0;
            for (int m = 0; m < histLen; ++m)
            {
                const double x = st.upHistory[static_cast<size_t>((st.upPos - m + histLen) % histLen)];
                const int je = 2 * m, jo = 2 * m + 1;
                if (je < halfBandTaps)
                    even += h[static_cast<size_t>(je)] * x;
                if (jo < halfBandTaps)
                    odd += h[static_cast<size_t>(jo)] * x;
            }
            st.buffer[static_cast<size_t>(2 * i)] = static_cast<float>(2.0 * even);
            st.buffer[static_cast<size_t>(2 * i + 1)] = static_cast<float>(2.0 * odd);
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

    const float* in = oversampled;
    for (int s = numStages - 1; s >= 0; --s)
    {
        Stage& st = *stagesData[static_cast<size_t>(s)];
        const auto& h = st.taps;
        const int outCount = numSamples << s;
        float* out = s == 0 ? output : stagesData[static_cast<size_t>(s - 1)]->buffer.data();

        for (int i = 0; i < outCount; ++i)
        {
            for (int p = 0; p < 2; ++p)
            {
                st.downPos = (st.downPos + 1) % halfBandTaps;
                st.downHistory[static_cast<size_t>(st.downPos)] = in[2 * i + p];
            }

            double acc = 0.0;
            for (int j = 0; j < halfBandTaps; ++j)
                acc += h[static_cast<size_t>(j)]
                       * st.downHistory[static_cast<size_t>((st.downPos - j + halfBandTaps) % halfBandTaps)];
            out[i] = static_cast<float>(acc);
        }
        in = out;
    }
}

} // namespace sm::dsp
