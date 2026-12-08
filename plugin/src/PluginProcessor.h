// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "sm/core/Engine.h"

#include <juce_audio_processors/juce_audio_processors.h>

/**
 * Thin JUCE shell around sm::Engine. Everything audible lives in the DSP core;
 * this class only maps host parameters, bus layouts and state onto it.
 */
class SuperModelerProcessor final : public juce::AudioProcessor
{
public:
    SuperModelerProcessor();

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState parameters;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void pushParameters() noexcept;

    sm::Engine engine;
    std::atomic<float>* inputGainDb = nullptr;
    std::atomic<float>* outputGainDb = nullptr;
    std::atomic<float>* gateDb = nullptr;
    std::atomic<float>*volume = nullptr, *treble = nullptr, *middle = nullptr, *bass = nullptr, *presence = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SuperModelerProcessor)
};
