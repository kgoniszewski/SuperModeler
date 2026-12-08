// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"

namespace ParamIDs
{
const juce::ParameterID inputGain{"input_gain", 1};
const juce::ParameterID outputGain{"output_gain", 1};
const juce::ParameterID gate{"gate_threshold", 1};
const juce::ParameterID volume{"amp_volume", 1};
const juce::ParameterID treble{"amp_treble", 1};
const juce::ParameterID middle{"amp_middle", 1};
const juce::ParameterID bass{"amp_bass", 1};
const juce::ParameterID presence{"amp_presence", 1};
} // namespace ParamIDs

SuperModelerProcessor::SuperModelerProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::mono(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "SuperModeler", createParameterLayout())
{
    inputGainDb = parameters.getRawParameterValue(ParamIDs::inputGain.getParamID());
    outputGainDb = parameters.getRawParameterValue(ParamIDs::outputGain.getParamID());
    gateDb = parameters.getRawParameterValue(ParamIDs::gate.getParamID());
    volume = parameters.getRawParameterValue(ParamIDs::volume.getParamID());
    treble = parameters.getRawParameterValue(ParamIDs::treble.getParamID());
    middle = parameters.getRawParameterValue(ParamIDs::middle.getParamID());
    bass = parameters.getRawParameterValue(ParamIDs::bass.getParamID());
    presence = parameters.getRawParameterValue(ParamIDs::presence.getParamID());
}

juce::AudioProcessorValueTreeState::ParameterLayout SuperModelerProcessor::createParameterLayout()
{
    const juce::NormalisableRange<float> range{sm::Engine::minGainDb, sm::Engine::maxGainDb, 0.1f};
    const auto dbAttributes = juce::AudioParameterFloatAttributes().withLabel("dB");

    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add(std::make_unique<juce::AudioParameterFloat>(ParamIDs::inputGain, "Input", range, 0.0f,
                                                           dbAttributes));
    layout.add(std::make_unique<juce::AudioParameterFloat>(ParamIDs::outputGain, "Output", range, -6.0f,
                                                           dbAttributes));

    layout.add(std::make_unique<juce::AudioParameterFloat>(
        ParamIDs::gate, "Gate", juce::NormalisableRange<float>{sm::Engine::gateOffDb, -20.0f, 0.5f}, sm::Engine::gateOffDb,
        juce::AudioParameterFloatAttributes().withLabel("dB").withStringFromValueFunction([](float v, int) {
            return v <= sm::Engine::gateOffDb ? juce::String("Off") : juce::String(v, 1) + " dB";
        })));

    // Amp knobs, 0..10 like the front panel.
    auto knob = [&](const juce::ParameterID& id, const juce::String& name, float def) {
        layout.add(std::make_unique<juce::AudioParameterFloat>(id, "Amp " + name,
                                                               juce::NormalisableRange<float>{0.0f, 10.0f, 0.01f}, def));
    };
    knob(ParamIDs::volume, "Volume", 3.5f);
    knob(ParamIDs::treble, "Treble", 6.0f);
    knob(ParamIDs::middle, "Middle", 5.0f);
    knob(ParamIDs::bass, "Bass", 5.0f);
    knob(ParamIDs::presence, "Presence", 5.0f);
    return layout;
}

bool SuperModelerProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();

    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;

    // Guitar in: mono -> mono, mono -> stereo or stereo -> stereo.
    return in == juce::AudioChannelSet::mono() || in == out;
}

void SuperModelerProcessor::pushParameters() noexcept
{
    engine.setInputGainDb(inputGainDb->load());
    engine.setOutputGainDb(outputGainDb->load());
    engine.setGateThresholdDb(gateDb->load());
    auto& c = engine.ampControls();
    c.volume.store(volume->load() * 0.1f);
    c.treble.store(treble->load() * 0.1f);
    c.middle.store(middle->load() * 0.1f);
    c.bass.store(bass->load() * 0.1f);
    c.presence.store(presence->load() * 0.1f);
}

void SuperModelerProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    pushParameters();
    engine.prepare({sampleRate, samplesPerBlock, getTotalNumOutputChannels()});
    setLatencySamples(engine.getLatencySamples());
}

void SuperModelerProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numIn = getTotalNumInputChannels();
    const int numOut = getTotalNumOutputChannels();
    const int numSamples = buffer.getNumSamples();

    // The engine's chain is mono: with a stereo input, mix it down into channel 0 first.
    if (numIn > 1)
    {
        buffer.addFrom(0, 0, buffer, 1, 0, numSamples);
        buffer.applyGain(0, 0, numSamples, 0.5f);
    }
    const int processChannels = numOut;

    pushParameters();
    engine.process({buffer.getArrayOfWritePointers(), processChannels, numSamples});
}

juce::AudioProcessorEditor* SuperModelerProcessor::createEditor()
{
    // M0: generated editor. The signal-chain editor arrives in M2/M4.
    return new juce::GenericAudioProcessorEditor(*this);
}

void SuperModelerProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    if (auto xml = parameters.copyState().createXml())
        copyXmlToBinary(*xml, destData);
}

void SuperModelerProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(parameters.state.getType()))
            parameters.replaceState(juce::ValueTree::fromXml(*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SuperModelerProcessor();
}
