// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <algorithm>
#include <cstring>

namespace
{
constexpr float gateOffDb = -96.0f; // the gate block is off at its minimum threshold
}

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
const juce::ParameterID cab{"cab_enabled", 1};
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
    cabEnabled = parameters.getRawParameterValue(ParamIDs::cab.getParamID());

    // M2b: a fixed chain (gate, amp, cab) driven by the M1 host parameters. The editable chain and
    // its generic host parameters arrive in M2c/M2d.
    auto ref = [](uint32_t slot, std::string_view type) {
        const auto info = sm::blocks::createBlock(type)->getInfo();
        return sm::ChainBlockRef{slot, std::string(type), std::make_shared<sm::ParameterStore>(info.parameters)};
    };
    const auto gate = ref(gateSlot, "dyn.noise_gate");
    const auto amp = ref(ampSlot, "amp.us_tweed_bass");
    const auto cab = ref(cabSlot, "cab.ir");
    gateStore = gate.store;
    ampStore = amp.store;
    cabStore = cab.store;
    sm::ChainLayout layout;
    for (const auto& r : {gate, amp, cab})
        layout.nodes.push_back(sm::ChainNode::single(r));
    engine.setLayout(layout);
}

sm::blocks::CabBlock* SuperModelerProcessor::cabBlock() const
{
    return dynamic_cast<sm::blocks::CabBlock*>(engine.findBlock(cabSlot));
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
        ParamIDs::gate, "Gate", juce::NormalisableRange<float>{gateOffDb, -20.0f, 0.5f}, gateOffDb,
        juce::AudioParameterFloatAttributes().withLabel("dB").withStringFromValueFunction([](float v, int) {
            return v <= gateOffDb ? juce::String("Off") : juce::String(v, 1) + " dB";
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

    layout.add(std::make_unique<juce::AudioParameterBool>(ParamIDs::cab, "Cab", true));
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
    gateStore->set(0, gateDb->load());
    ampStore->set(sm::blocks::TweedAmpBlock::volume, volume->load());
    ampStore->set(sm::blocks::TweedAmpBlock::treble, treble->load());
    ampStore->set(sm::blocks::TweedAmpBlock::middle, middle->load());
    ampStore->set(sm::blocks::TweedAmpBlock::bass, bass->load());
    ampStore->set(sm::blocks::TweedAmpBlock::presence, presence->load());
    cabStore->enabled.store(cabEnabled->load() >= 0.5f);
}

void SuperModelerProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    pushParameters();
    engine.prepare({sampleRate, samplesPerBlock, getTotalNumOutputChannels()});
    setLatencySamples(engine.getLatencySamples());

    // An IR restored with the state before the chain existed goes in now.
    const juce::ScopedLock lock(impulseLock);
    if (!userImpulse.samples.empty())
        if (auto* cab = cabBlock())
            cab->getCabinet().loadUserImpulse(userImpulse.samples, userImpulse.sampleRate,
                                              userImpulse.name.toStdString());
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
    return new SuperModelerEditor(*this);
}

namespace
{
const juce::Identifier cabImpulseTag{"CabImpulse"};
} // namespace

juce::String SuperModelerProcessor::loadImpulseFile(const juce::File& file)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (reader == nullptr)
        return "Not a readable audio file: " + file.getFileName();
    if (reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
        return "The file has no audio: " + file.getFileName();

    // Read a little more than the cab keeps, so it can fade the cut; use the first channel.
    const auto maxSamples = static_cast<juce::int64>(sm::dsp::Cabinet::maxImpulseSeconds * reader->sampleRate) * 2;
    const int length = static_cast<int>(std::min(reader->lengthInSamples, maxSamples));
    juce::AudioBuffer<float> buffer(static_cast<int>(reader->numChannels), length);
    if (!reader->read(&buffer, 0, length, 0, true, true))
        return "Could not read " + file.getFileName();

    UserImpulse ir;
    ir.samples.assign(buffer.getReadPointer(0), buffer.getReadPointer(0) + length);
    ir.sampleRate = reader->sampleRate;
    ir.name = file.getFileNameWithoutExtension();
    applyUserImpulse(std::move(ir));
    return {};
}

void SuperModelerProcessor::applyUserImpulse(UserImpulse ir)
{
    if (auto* cab = cabBlock())
        cab->getCabinet().loadUserImpulse(ir.samples, ir.sampleRate, ir.name.toStdString());
    const juce::ScopedLock lock(impulseLock);
    userImpulse = std::move(ir);
}

void SuperModelerProcessor::useBuiltInImpulse()
{
    if (auto* cab = cabBlock())
        cab->getCabinet().useBuiltIn();
    const juce::ScopedLock lock(impulseLock);
    userImpulse = {};
}

juce::String SuperModelerProcessor::getImpulseName() const
{
    if (auto* cab = cabBlock())
        return juce::String(cab->getCabinet().getImpulseName());
    const juce::ScopedLock lock(impulseLock);
    return userImpulse.samples.empty() ? juce::String(sm::dsp::Cabinet::builtInName()) : userImpulse.name;
}

void SuperModelerProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = parameters.copyState();
    {
        // The IR travels with the project, so it reloads on another machine and inside the AUv3 sandbox.
        const juce::ScopedLock lock(impulseLock);
        if (!userImpulse.samples.empty())
        {
            juce::ValueTree cab(cabImpulseTag);
            cab.setProperty("name", userImpulse.name, nullptr);
            cab.setProperty("sampleRate", userImpulse.sampleRate, nullptr);
            cab.setProperty("samples",
                            juce::MemoryBlock(userImpulse.samples.data(), userImpulse.samples.size() * sizeof(float)),
                            nullptr);
            state.appendChild(cab, nullptr);
        }
    }
    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, destData);
}

void SuperModelerProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary(data, sizeInBytes);
    if (xml == nullptr || !xml->hasTagName(parameters.state.getType()))
        return;

    auto state = juce::ValueTree::fromXml(*xml);
    const auto cab = state.getChildWithName(cabImpulseTag);
    state.removeChild(cab, nullptr);
    parameters.replaceState(state);

    const auto* block = cab.isValid() ? cab.getProperty("samples").getBinaryData() : nullptr;
    const double rate = cab.getProperty("sampleRate", 0.0);
    if (block != nullptr && block->getSize() >= sizeof(float) && rate > 0.0)
    {
        UserImpulse ir;
        ir.samples.resize(block->getSize() / sizeof(float));
        std::memcpy(ir.samples.data(), block->getData(), ir.samples.size() * sizeof(float));
        ir.sampleRate = rate;
        ir.name = cab.getProperty("name").toString();
        applyUserImpulse(std::move(ir));
    }
    else
    {
        useBuiltInImpulse();
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SuperModelerProcessor();
}
