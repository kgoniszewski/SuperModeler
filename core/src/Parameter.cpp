// SPDX-License-Identifier: GPL-3.0-only
#include "sm/core/Parameter.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace sm
{

float ParameterSpec::clamp(float value) const noexcept
{
    const float v = std::clamp(value, minValue, maxValue);
    if (curve == ParameterCurve::Choice || curve == ParameterCurve::Toggle)
        return std::round(v);
    return v;
}

float ParameterSpec::toNormalised(float value) const noexcept
{
    const float v = clamp(value);
    if (maxValue <= minValue)
        return 0.0f;
    if (curve == ParameterCurve::Logarithmic)
        return std::log(v / minValue) / std::log(maxValue / minValue);
    return (v - minValue) / (maxValue - minValue);
}

float ParameterSpec::fromNormalised(float normalised) const noexcept
{
    const float n = std::clamp(normalised, 0.0f, 1.0f);
    if (curve == ParameterCurve::Logarithmic)
        return clamp(minValue * std::pow(maxValue / minValue, n));
    return clamp(minValue + n * (maxValue - minValue));
}

std::string ParameterSpec::toText(float value) const
{
    const float v = clamp(value);
    switch (curve)
    {
    case ParameterCurve::Toggle:
        return v >= 0.5f ? "On" : "Off";
    case ParameterCurve::Choice:
    {
        const auto i = static_cast<size_t>(v);
        return i < choices.size() ? choices[i] : std::to_string(i);
    }
    case ParameterCurve::Linear:
    case ParameterCurve::Logarithmic:
        break;
    }

    // Enough digits to see a change, no more.
    const float a = std::abs(v);
    const int decimals = a >= 100.0f ? 0 : a >= 10.0f ? 1 : 2;
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, "%.*f", decimals, static_cast<double>(v));
    std::string text(buffer);
    if (!unit.empty())
        text += " " + unit;
    return text;
}

ParameterSpec ParameterSpec::linear(std::string id, std::string name, float min, float max, float def, std::string unit)
{
    return {std::move(id), std::move(name), std::move(unit), min, max, def, ParameterCurve::Linear, {}};
}

ParameterSpec ParameterSpec::logarithmic(std::string id, std::string name, float min, float max, float def,
                                         std::string unit)
{
    return {std::move(id), std::move(name), std::move(unit), min, max, def, ParameterCurve::Logarithmic, {}};
}

ParameterSpec ParameterSpec::knob(std::string id, std::string name, float def)
{
    return linear(std::move(id), std::move(name), 0.0f, 10.0f, def);
}

ParameterSpec ParameterSpec::choice(std::string id, std::string name, std::vector<std::string> list, int def)
{
    const auto last = static_cast<float>(std::max<size_t>(list.size(), 1) - 1);
    return {std::move(id), std::move(name), {}, 0.0f, last, static_cast<float>(def), ParameterCurve::Choice,
            std::move(list)};
}

ParameterSpec ParameterSpec::toggle(std::string id, std::string name, bool def)
{
    return {std::move(id), std::move(name), {}, 0.0f, 1.0f, def ? 1.0f : 0.0f, ParameterCurve::Toggle, {}};
}

} // namespace sm
