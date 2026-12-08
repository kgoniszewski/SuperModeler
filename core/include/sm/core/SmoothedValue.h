// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cmath>
#include <functional>

namespace sm
{

/** Exact float comparison without tripping -Wfloat-equal; use only where exactness is intended. */
inline bool exactlyEqual(float a, float b) noexcept
{
    return std::equal_to<float>{}(a, b);
}

inline bool exactlyEqual(double a, double b) noexcept
{
    return std::equal_to<double>{}(a, b);
}

/** Linear ramp towards a target over a fixed time, used to avoid zipper noise on parameter changes. */
class SmoothedValue
{
public:
    void prepare(double sampleRate, double rampSeconds) noexcept
    {
        rampLength = rampSeconds > 0.0 ? static_cast<int>(std::lround(sampleRate * rampSeconds)) : 0;
        setCurrentAndTarget(target);
    }

    void setTarget(float newTarget) noexcept
    {
        if (exactlyEqual(newTarget, target))
            return;

        target = newTarget;

        if (rampLength <= 0)
        {
            current = target;
            stepsLeft = 0;
            return;
        }

        stepsLeft = rampLength;
        step = (target - current) / static_cast<float>(rampLength);
    }

    void setCurrentAndTarget(float value) noexcept
    {
        current = target = value;
        stepsLeft = 0;
        step = 0.0f;
    }

    float next() noexcept
    {
        if (stepsLeft <= 0)
            return target;

        --stepsLeft;
        current = stepsLeft == 0 ? target : current + step;
        return current;
    }

    bool isSmoothing() const noexcept { return stepsLeft > 0; }
    float getTarget() const noexcept { return target; }

private:
    float current = 0.0f;
    float target = 0.0f;
    float step = 0.0f;
    int rampLength = 0;
    int stepsLeft = 0;
};

inline float decibelsToGain(float decibels) noexcept
{
    return decibels <= -100.0f ? 0.0f : std::pow(10.0f, decibels * 0.05f);
}

} // namespace sm
