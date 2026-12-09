// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <string>
#include <vector>

namespace sm
{

/** How a parameter's value maps onto a 0..1 control (knob, host automation). */
enum class ParameterCurve
{
    Linear,      // even steps between min and max
    Logarithmic, // even ratios: frequencies, times (min must be > 0)
    Choice,      // whole numbers 0..choices-1
    Toggle,      // 0 or 1
};

/**
 * Description of one block parameter. Everything else is generated from it: host automation,
 * the generic UI, preset storage and the text shown to the user.
 */
struct ParameterSpec
{
    std::string id;   // stable, stored in presets: never rename once released
    std::string name; // shown to the user
    std::string unit; // "dB", "ms", "Hz", "%" or empty
    float minValue = 0.0f;
    float maxValue = 1.0f;
    float defaultValue = 0.0f;
    ParameterCurve curve = ParameterCurve::Linear;
    std::vector<std::string> choices; // for Choice

    float clamp(float value) const noexcept;
    float toNormalised(float value) const noexcept;
    float fromNormalised(float normalised) const noexcept;
    std::string toText(float value) const;

    static ParameterSpec linear(std::string id, std::string name, float min, float max, float def,
                                std::string unit = {});
    static ParameterSpec logarithmic(std::string id, std::string name, float min, float max, float def,
                                     std::string unit = {});
    /** A 0..10 knob, like a front panel. */
    static ParameterSpec knob(std::string id, std::string name, float def);
    static ParameterSpec choice(std::string id, std::string name, std::vector<std::string> choices, int def);
    static ParameterSpec toggle(std::string id, std::string name, bool def);
};

} // namespace sm
