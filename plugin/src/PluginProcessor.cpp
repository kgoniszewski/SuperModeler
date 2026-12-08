// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"

namespace ParamIDs
{
const juce::ParameterID inputGain{"input_gain", 1};
const juce::ParameterID outputGain{"output_gain", 1};
} // namespace ParamIDs

SuperModelerProcessor::SuperModelerProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::mono(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "SuperModeler", createParameterLayout())
{
    inputGainDb = parameters.getRawParameterValue(ParamIDs::inputGain.getParamID());
    outputGainDb = parameters.getRawParameterValue(ParamIDs::outputGain.getParamID());
}

juce::AudioProcessorValueTreeState::ParameterLayout SuperModelerProcessor::createParameterLayout()
{
    const juce::NormalisableRange<float> range{sm::Engine::minGainDb, sm::Engine::maxGainDb, 0.1f};
    const auto dbAttributes = juce::AudioParameterFloatAttributes().withLabel("dB");

    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add(std::make_unique<juce::AudioParameterFloat>(ParamIDs::inputGain, "Input", range, 0.0f,
                                                           dbAttributes));
    layout.add(std::make_unique<juce::AudioParameterFloat>(ParamIDs::outputGain, "Output", range, 0.0f,
                                                           dbAttributes));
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

void SuperModelerProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    engine.setInputGainDb(inputGainDb->load());
    engine.setOutputGainDb(outputGainDb->load());
    engine.prepare({sampleRate, samplesPerBlock, getTotalNumOutputChannels()});
}

void SuperModelerProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numIn = getTotalNumInputChannels();
    const int numOut = getTotalNumOutputChannels();
    const int numSamples = buffer.getNumSamples();

    // Mono guitar in, stereo out: the M0 chain is mono, then copied to every output channel.
    const int processChannels = numIn == 1 ? 1 : numOut;

    engine.setInputGainDb(inputGainDb->load());
    engine.setOutputGainDb(outputGainDb->load());
    engine.process({buffer.getArrayOfWritePointers(), processChannels, numSamples});

    for (int ch = processChannels; ch < numOut; ++ch)
        buffer.copyFrom(ch, 0, buffer, 0, 0, numSamples);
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
