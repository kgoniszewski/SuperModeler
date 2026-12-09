// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "PluginProcessor.h"

#include <juce_audio_utils/juce_audio_utils.h>

/**
 * M1 editor: the generated parameter list plus a cab bar to load an IR file.
 * The real signal-chain editor arrives in M2/M4.
 */
class SuperModelerEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SuperModelerEditor(SuperModelerProcessor&);

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void chooseImpulseFile();
    /** The first cab block of the chain, or 0. */
    uint32_t cabSlot() const;

    SuperModelerProcessor& processor;
    juce::GenericAudioProcessorEditor parameterEditor;
    juce::Label cabLabel;
    juce::TextButton loadButton{"Load IR..."};
    juce::TextButton builtInButton{"Built-in"};
    std::unique_ptr<juce::FileChooser> chooser;

    static constexpr int barHeight = 36;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SuperModelerEditor)
};
