// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "sm/core/Block.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <memory>
#include <vector>

/**
 * A host-automatable control that drives one block parameter (or a block's on/off switch). Hosts
 * need a fixed parameter list, while the chain changes, so the plug-in exposes a fixed number of
 * these and maps them onto whatever blocks the chain holds. A mapping follows its block when the
 * block moves.
 *
 * setValue()/getValue() run on any thread and only touch atomics; assign() runs on the message thread.
 */
class AssignableParameter final : public juce::AudioProcessorParameterWithID
{
public:
    AssignableParameter(int number, const juce::String& paramId);

    struct Target
    {
        std::shared_ptr<sm::ParameterStore> store;
        int index = -1; // -1: the block's on/off switch
        sm::ParameterSpec spec;
        juce::String name;
    };

    /** Message thread. nullptr frees the control. */
    void assign(std::unique_ptr<Target> target);
    bool isAssigned() const noexcept { return current.load() != nullptr; }

    float getValue() const override;
    void setValue(float newValue) override;
    float getDefaultValue() const override;
    juce::String getName(int maximumStringLength) const override;
    juce::String getLabel() const override;
    juce::String getText(float normalisedValue, int maximumStringLength) const override;
    float getValueForText(const juce::String& text) const override;
    bool isDiscrete() const override { return false; }

private:
    int number;
    std::atomic<const Target*> current{nullptr};
    std::vector<std::unique_ptr<Target>> keepAlive; // a host thread may still read an old target
};
