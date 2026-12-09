// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "AssignableParameter.h"

#include "sm/blocks/Blocks.h"
#include "sm/core/ChainEdit.h"
#include "sm/core/Engine.h"
#include "sm/core/Preset.h"

#include <juce_audio_processors/juce_audio_processors.h>

/**
 * Thin JUCE shell around sm::Engine. Everything audible lives in the DSP core; this class keeps
 * the editable chain (the "model"), maps host controls onto it and stores it as JSON state.
 *
 * Model edits (add, remove, move blocks, IRs, state) happen on the message thread.
 */
class SuperModelerProcessor final : public juce::AudioProcessor, private juce::Timer
{
public:
    /** Host-automatable controls mapped onto block parameters. */
    static constexpr int numControls = 128;

    SuperModelerProcessor();
    ~SuperModelerProcessor() override;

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
    double getTailLengthSeconds() const override { return engine.getTailSeconds(); }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // ---- Model (message thread) ----

    const sm::ChainLayout& getLayout() const noexcept { return layout; }
    /** Adds a block; its parameters get free host controls. Returns the slot id or 0. */
    uint32_t addBlock(std::string_view typeId, const sm::ChainPosition& position);
    uint32_t appendBlock(std::string_view typeId);
    void removeBlock(uint32_t slotId);
    void moveBlock(uint32_t slotId, const sm::ChainPosition& to);
    uint32_t addSplit(size_t node);
    void removeSplit(size_t node);

    /** Sets a block parameter from the UI; tells the host when the parameter has a control. */
    void setBlockParameter(uint32_t slotId, int index, float value);
    void setBlockEnabled(uint32_t slotId, bool enabled);
    /** The host control driving a block parameter (index -1: on/off), or nullptr. */
    AssignableParameter* controlFor(uint32_t slotId, int index) const;

    /** Loads an IR file into a cab block; returns an error message, or empty on success. */
    juce::String loadImpulseFile(uint32_t cabSlot, const juce::File& file);
    void useBuiltInImpulse(uint32_t cabSlot);
    juce::String getImpulseName(uint32_t cabSlot) const;

    /** The whole sound as a preset, and back. */
    sm::Preset makePreset() const;
    void applyPreset(const sm::Preset& preset);

    juce::AudioParameterFloat* getInputGainParameter() const noexcept { return inputGain; }
    juce::AudioParameterFloat* getOutputGainParameter() const noexcept { return outputGain; }

    /**
     * Blind mode, for listening tests: the editor shows each block by its category only ("Amp",
     * "Drive"...), never by its model name. Message thread; not saved in presets.
     */
    bool isBlindMode() const noexcept { return blindMode; }
    void setBlindMode(bool on) noexcept { blindMode = on; }

    /** Bumped on every structural change, so editors know to rebuild. */
    int getLayoutVersion() const noexcept { return layoutVersion; }

private:
    bool blindMode = false;
    void timerCallback() override;
    void layoutChanged(bool autoAssignNew);
    void applyImpulses();
    void applyAutomation();
    void autoAssign(const sm::ChainBlockRef& ref);
    static sm::Preset defaultPreset();
    static std::optional<sm::Preset> migrateM1State(const juce::XmlElement& xml);

    sm::Engine engine;
    juce::AudioParameterFloat* inputGain = nullptr;
    juce::AudioParameterFloat* outputGain = nullptr;
    std::vector<AssignableParameter*> controls;

    // The model.
    sm::ChainLayout layout;
    std::map<uint32_t, sm::StoredImpulse> impulses;
    std::vector<std::optional<sm::AutomationTarget>> automation;
    std::string presetName;
    int layoutVersion = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SuperModelerProcessor)
};
