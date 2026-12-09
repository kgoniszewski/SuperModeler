// SPDX-License-Identifier: GPL-3.0-only
#include "AssignableParameter.h"

AssignableParameter::AssignableParameter(int controlNumber, const juce::String& paramId)
    : AudioProcessorParameterWithID(juce::ParameterID{paramId, 1}, "Control " + juce::String(controlNumber)),
      number(controlNumber)
{
}

void AssignableParameter::assign(std::unique_ptr<Target> target)
{
    current.store(target.get());
    if (target)
        keepAlive.push_back(std::move(target));
}

float AssignableParameter::getValue() const
{
    const Target* t = current.load();
    if (t == nullptr)
        return 0.0f;
    if (t->index < 0)
        return t->store->enabled.load() ? 1.0f : 0.0f;
    return t->spec.toNormalised(t->store->get(static_cast<size_t>(t->index)));
}

void AssignableParameter::setValue(float newValue)
{
    const Target* t = current.load();
    if (t == nullptr)
        return;
    if (t->index < 0)
        t->store->enabled.store(newValue >= 0.5f);
    else
        t->store->set(static_cast<size_t>(t->index), t->spec.fromNormalised(newValue));
}

float AssignableParameter::getDefaultValue() const
{
    const Target* t = current.load();
    if (t == nullptr)
        return 0.0f;
    return t->index < 0 ? 1.0f : t->spec.toNormalised(t->spec.defaultValue);
}

juce::String AssignableParameter::getName(int maximumStringLength) const
{
    const Target* t = current.load();
    const auto text = t != nullptr ? t->name : "Control " + juce::String(number);
    return maximumStringLength > 0 ? text.substring(0, maximumStringLength) : text;
}

juce::String AssignableParameter::getLabel() const
{
    const Target* t = current.load();
    return t != nullptr && t->index >= 0 ? juce::String(t->spec.unit) : juce::String();
}

juce::String AssignableParameter::getText(float normalisedValue, int maximumStringLength) const
{
    const Target* t = current.load();
    juce::String text;
    if (t == nullptr)
        text = "-";
    else if (t->index < 0)
        text = normalisedValue >= 0.5f ? "On" : "Off";
    else
        text = t->spec.toText(t->spec.fromNormalised(normalisedValue));
    return maximumStringLength > 0 ? text.substring(0, maximumStringLength) : text;
}

float AssignableParameter::getValueForText(const juce::String& text) const
{
    const Target* t = current.load();
    if (t == nullptr)
        return 0.0f;
    if (t->index < 0)
        return text.trim().equalsIgnoreCase("on") || text.getFloatValue() >= 0.5f ? 1.0f : 0.0f;
    if (t->spec.curve == sm::ParameterCurve::Choice)
        for (size_t i = 0; i < t->spec.choices.size(); ++i)
            if (text.trim().equalsIgnoreCase(juce::String(t->spec.choices[i])))
                return t->spec.toNormalised(static_cast<float>(i));
    return t->spec.toNormalised(text.getFloatValue());
}
