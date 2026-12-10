// SPDX-License-Identifier: GPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"

#include "SuperModelerPresets.h"

#include <algorithm>
#include <cstring>

namespace
{
const juce::ParameterID inputGainId{"input_gain", 1};
const juce::ParameterID outputGainId{"output_gain", 1};

juce::String controlId(int number)
{
    return "ctrl_" + juce::String(number).paddedLeft('0', 3);
}

juce::String blockName(const sm::ChainBlockRef& ref)
{
    const auto block = sm::blocks::createBlock(ref.typeId);
    return block ? juce::String(block->getInfo().name) : juce::String(ref.typeId);
}
} // namespace

SuperModelerProcessor::SuperModelerProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::mono(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true))
{
    const juce::NormalisableRange<float> range{sm::Engine::minGainDb, sm::Engine::maxGainDb, 0.1f};
    const auto db = juce::AudioParameterFloatAttributes().withLabel("dB");
    addParameter(inputGain = new juce::AudioParameterFloat(inputGainId, "Input", range, 0.0f, db));
    addParameter(outputGain = new juce::AudioParameterFloat(outputGainId, "Output", range, -6.0f, db));
    for (int i = 1; i <= numControls; ++i)
    {
        auto* control = new AssignableParameter(i, controlId(i));
        controls.push_back(control);
        addParameter(control);
    }

    loadFactoryPresets();
    library.setUserFolder(juce::File::getSpecialLocation(juce::File::userMusicDirectory)
                              .getChildFile("SuperModeler")
                              .getChildFile("Presets")
                              .getFullPathName()
                              .toStdString());
    applyPreset(defaultPreset());
    startTimerHz(2); // frees retired chains
}

SuperModelerProcessor::~SuperModelerProcessor()
{
    stopTimer();
}

sm::Preset SuperModelerProcessor::defaultPreset()
{
    sm::Preset preset;
    preset.name = "Default";
    sm::chain::append(preset.layout, "dyn.noise_gate");
    sm::chain::append(preset.layout, "amp.us_tweed_bass");
    sm::chain::append(preset.layout, "cab.ir");
    // Every control at its default and every block on, so a new instance matches the defaults the
    // host controls report (hosts and validators may check this).
    return preset; // automation is filled in by auto-assignment
}

// ---- Audio -----------------------------------------------------------------------------------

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
    engine.setInputGainDb(inputGain->get());
    engine.setOutputGainDb(outputGain->get());
    engine.prepare({sampleRate, samplesPerBlock, getTotalNumOutputChannels()});
    tuner.prepare(sampleRate);
    applyImpulses();
    setLatencySamples(engine.getLatencySamples());
}

void SuperModelerProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    engine.setInputGainDb(inputGain->get());
    engine.setOutputGainDb(outputGain->get());

    const bool stereoIn = getTotalNumInputChannels() > 1;
    if (getTotalNumInputChannels() > 0)
        raisePeak(inputPeak, buffer.getMagnitude(0, 0, buffer.getNumSamples()));
    const bool tunerOn = tunerActive.load(std::memory_order_relaxed);
    if (tunerOn && getTotalNumInputChannels() > 0)
        tuner.push(buffer.getReadPointer(0), buffer.getNumSamples()); // the dry guitar, before input gain
    engine.process({buffer.getArrayOfWritePointers(), getTotalNumOutputChannels(), buffer.getNumSamples()}, stereoIn);

    // Mute for tuning with a short ramp, so switching doesn't click.
    const bool mute = tunerOn && tunerMutes.load(std::memory_order_relaxed);
    if (mute || outputMuted)
        for (int ch = 0; ch < getTotalNumOutputChannels(); ++ch)
            buffer.applyGainRamp(ch, 0, buffer.getNumSamples(), outputMuted ? 0.0f : 1.0f, mute ? 0.0f : 1.0f);
    outputMuted = mute;
    raisePeak(outputPeak, buffer.getMagnitude(0, buffer.getNumSamples()));
}

void SuperModelerProcessor::raisePeak(std::atomic<float>& peak, float value) noexcept
{
    float current = peak.load(std::memory_order_relaxed);
    while (value > current && !peak.compare_exchange_weak(current, value, std::memory_order_relaxed))
    {
    }
}

void SuperModelerProcessor::setTunerActive(bool on) noexcept
{
    if (on && !tunerActive.load())
        tuner.clearReading(); // no stale note from the last time
    tunerActive.store(on);
}

void SuperModelerProcessor::timerCallback()
{
    engine.collectGarbage();
}

// ---- Model -----------------------------------------------------------------------------------

void SuperModelerProcessor::layoutChanged(bool autoAssignNew)
{
    // Drop what belongs to blocks that are gone.
    std::erase_if(impulses, [&](const auto& kv) { return sm::chain::findBlock(layout, kv.first) == nullptr; });
    for (auto& a : automation)
        if (a && sm::chain::findBlock(layout, a->slotId) == nullptr)
            a.reset();

    if (autoAssignNew)
        for (const auto* ref : sm::chain::allBlocks(layout))
        {
            const bool mapped = std::any_of(automation.begin(), automation.end(),
                                            [&](const auto& a) { return a && a->slotId == ref->slotId; });
            if (!mapped)
                autoAssign(*ref);
        }

    engine.setLayout(layout);
    applyImpulses();
    applyAutomation();
    ++layoutVersion;
    setLatencySamples(engine.getLatencySamples());
}

void SuperModelerProcessor::autoAssign(const sm::ChainBlockRef& ref)
{
    const auto block = sm::blocks::createBlock(ref.typeId);
    if (!block)
        return;
    automation.resize(numControls);
    auto assignNext = [&](const std::string& paramId) {
        for (auto& a : automation)
            if (!a)
            {
                a = sm::AutomationTarget{ref.slotId, paramId};
                return;
            }
    };
    if (ref.typeId != sm::blocks::mixerTypeId)
        assignNext(std::string(sm::AutomationTarget::enabledId));
    for (const auto& spec : block->getInfo().parameters)
        assignNext(spec.id);
}

void SuperModelerProcessor::applyAutomation()
{
    automation.resize(numControls);

    // Number repeated block types ("Delay 2") so names stay distinct in the host.
    std::map<uint32_t, juce::String> names;
    std::map<std::string, int> seen;
    for (const auto* ref : sm::chain::allBlocks(layout))
    {
        const int n = ++seen[ref->typeId];
        names[ref->slotId] = blockName(*ref) + (n > 1 ? " " + juce::String(n) : juce::String());
    }

    for (size_t i = 0; i < controls.size(); ++i)
    {
        const auto& a = automation[i];
        const auto* ref = a ? sm::chain::findBlock(layout, a->slotId) : nullptr;
        if (ref == nullptr)
        {
            controls[i]->assign(nullptr);
            continue;
        }
        const auto info = sm::blocks::createBlock(ref->typeId)->getInfo();
        auto target = std::make_unique<AssignableParameter::Target>();
        target->store = ref->store;
        if (a->parameterId == sm::AutomationTarget::enabledId)
        {
            target->index = -1;
            target->name = names[ref->slotId] + " On";
        }
        else
        {
            target->index = info.indexOf(a->parameterId);
            if (target->index < 0)
            {
                controls[i]->assign(nullptr);
                continue;
            }
            target->spec = info.parameters[static_cast<size_t>(target->index)];
            target->name = names[ref->slotId] + " " + juce::String(target->spec.name);
        }
        controls[i]->assign(std::move(target));
    }
    updateHostDisplay(ChangeDetails().withParameterInfoChanged(true));
}

void SuperModelerProcessor::applyImpulses()
{
    for (const auto* ref : sm::chain::allBlocks(layout))
    {
        auto* cab = dynamic_cast<sm::blocks::CabBlock*>(engine.findBlock(ref->slotId));
        if (cab == nullptr)
            continue;
        const auto it = impulses.find(ref->slotId);
        auto& cabinet = cab->getCabinet();
        if (it == impulses.end())
        {
            if (!cabinet.isUsingBuiltIn())
                cabinet.useBuiltIn();
        }
        else if (cabinet.isUsingBuiltIn() || cabinet.getImpulseName() != it->second.name
                 || cabinet.getUserImpulse().size() != it->second.samples.size())
            cabinet.loadUserImpulse(it->second.samples, it->second.sampleRate, it->second.name);
    }
}

uint32_t SuperModelerProcessor::addBlock(std::string_view typeId, const sm::ChainPosition& position)
{
    const auto id = sm::chain::insert(layout, position, typeId);
    if (id != 0)
        layoutChanged(true);
    return id;
}

uint32_t SuperModelerProcessor::appendBlock(std::string_view typeId)
{
    return addBlock(typeId, {layout.nodes.size(), -1, 0});
}

void SuperModelerProcessor::removeBlock(uint32_t slotId)
{
    if (sm::chain::remove(layout, slotId))
        layoutChanged(false);
}

void SuperModelerProcessor::moveBlock(uint32_t slotId, const sm::ChainPosition& to)
{
    if (sm::chain::move(layout, slotId, to))
        layoutChanged(false);
}

bool SuperModelerProcessor::replaceBlock(uint32_t slotId, std::string_view typeId)
{
    const auto* old = sm::chain::findBlock(layout, slotId);
    if (old == nullptr || old->typeId == typeId || !sm::chain::replace(layout, slotId, typeId))
        return false;

    // Host controls keep the knobs both types share (Treble stays on its control); the others
    // are freed and the new type's remaining knobs take free controls.
    const auto info = sm::blocks::createBlock(typeId)->getInfo();
    automation.resize(numControls);
    for (auto& a : automation)
        if (a && a->slotId == slotId && a->parameterId != sm::AutomationTarget::enabledId
            && info.indexOf(a->parameterId) < 0)
            a.reset();
    for (const auto& spec : info.parameters)
    {
        const bool mapped = std::any_of(automation.begin(), automation.end(), [&](const auto& a) {
            return a && a->slotId == slotId && a->parameterId == spec.id;
        });
        if (mapped)
            continue;
        if (auto free = std::find_if(automation.begin(), automation.end(), [](const auto& a) { return !a.has_value(); });
            free != automation.end())
            *free = sm::AutomationTarget{slotId, spec.id};
    }
    impulses.erase(slotId);
    layoutChanged(false);
    return true;
}

uint32_t SuperModelerProcessor::addSplit(size_t node)
{
    const auto id = sm::chain::insertSplit(layout, node);
    layoutChanged(true);
    return id;
}

void SuperModelerProcessor::removeSplit(size_t node)
{
    if (sm::chain::removeSplit(layout, node))
        layoutChanged(false);
}

AssignableParameter* SuperModelerProcessor::controlFor(uint32_t slotId, int index) const
{
    const auto* ref = sm::chain::findBlock(layout, slotId);
    if (ref == nullptr)
        return nullptr;
    std::string paramId(sm::AutomationTarget::enabledId);
    if (index >= 0)
    {
        const auto info = sm::blocks::createBlock(ref->typeId)->getInfo();
        if (index >= static_cast<int>(info.parameters.size()))
            return nullptr;
        paramId = info.parameters[static_cast<size_t>(index)].id;
    }
    for (size_t i = 0; i < automation.size() && i < controls.size(); ++i)
        if (automation[i] && automation[i]->slotId == slotId && automation[i]->parameterId == paramId)
            return controls[i];
    return nullptr;
}

void SuperModelerProcessor::setBlockParameter(uint32_t slotId, int index, float value)
{
    const auto* ref = sm::chain::findBlock(layout, slotId);
    if (ref == nullptr || index < 0)
        return;
    const auto info = sm::blocks::createBlock(ref->typeId)->getInfo();
    if (index >= static_cast<int>(info.parameters.size()))
        return;
    const auto& spec = info.parameters[static_cast<size_t>(index)];
    if (auto* control = controlFor(slotId, index))
        control->setValueNotifyingHost(spec.toNormalised(value));
    else
        ref->store->set(static_cast<size_t>(index), spec.clamp(value));
}

void SuperModelerProcessor::setBlockEnabled(uint32_t slotId, bool enabled)
{
    const auto* ref = sm::chain::findBlock(layout, slotId);
    if (ref == nullptr)
        return;
    if (auto* control = controlFor(slotId, -1))
        control->setValueNotifyingHost(enabled ? 1.0f : 0.0f);
    else
        ref->store->enabled = enabled;
}

juce::String SuperModelerProcessor::loadImpulseFile(uint32_t cabSlot, const juce::File& file)
{
    const auto* ref = sm::chain::findBlock(layout, cabSlot);
    if (ref == nullptr || ref->typeId != "cab.ir")
        return "No cab block to load the IR into.";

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

    // Store it as the cab will play it (trimmed, level-matched), so the state holds the same IR.
    sm::dsp::Cabinet probe;
    probe.loadUserImpulse({buffer.getReadPointer(0), buffer.getReadPointer(0) + length}, reader->sampleRate,
                          file.getFileNameWithoutExtension().toStdString());
    impulses[cabSlot] = {probe.getUserImpulse(), probe.getUserImpulseRate(), probe.getImpulseName()};
    applyImpulses();
    return {};
}

void SuperModelerProcessor::useBuiltInImpulse(uint32_t cabSlot)
{
    impulses.erase(cabSlot);
    applyImpulses();
}

juce::String SuperModelerProcessor::getImpulseName(uint32_t cabSlot) const
{
    const auto it = impulses.find(cabSlot);
    return it != impulses.end() ? juce::String(it->second.name) : juce::String(sm::dsp::Cabinet::builtInName());
}

// ---- State -----------------------------------------------------------------------------------

sm::Preset SuperModelerProcessor::makePreset() const
{
    sm::Preset preset;
    preset.name = presetName;
    preset.inputGainDb = inputGain->get();
    preset.outputGainDb = outputGain->get();
    preset.layout = layout;
    preset.impulses = impulses;
    preset.automation = automation;
    return preset;
}

void SuperModelerProcessor::applyPreset(const sm::Preset& preset)
{
    presetName = preset.name;
    presetKey.clear();
    ++presetVersion;
    *inputGain = preset.inputGainDb;
    *outputGain = preset.outputGainDb;
    layout = preset.layout;
    impulses = preset.impulses;
    automation = preset.automation;
    // A preset without an automation map (new or hand-written) gets one.
    const bool hasMap = std::any_of(automation.begin(), automation.end(), [](const auto& a) { return a.has_value(); });
    layoutChanged(!hasMap);
}

// ---- Preset library ----------------------------------------------------------------------------

void SuperModelerProcessor::loadFactoryPresets()
{
    // index.txt lists "Category/Name.smpreset" in browser order; the files are embedded by name.
    auto resource = [](const juce::String& fileName) -> juce::String {
        for (int i = 0; i < SuperModelerPresets::namedResourceListSize; ++i)
            if (fileName == SuperModelerPresets::originalFilenames[i])
            {
                int size = 0;
                if (const auto* data = SuperModelerPresets::getNamedResource(SuperModelerPresets::namedResourceList[i], size))
                    return juce::String::fromUTF8(data, size);
            }
        return {};
    };
    for (const auto& line : juce::StringArray::fromLines(resource("index.txt")))
    {
        const auto entry = line.trim();
        if (entry.isEmpty())
            continue;
        const auto category = entry.upToFirstOccurrenceOf("/", false, false);
        const bool added = library.addFactory(category.toStdString(),
                                              resource(entry.fromFirstOccurrenceOf("/", false, false)).toStdString());
        jassertquiet(added);
    }
}

juce::String SuperModelerProcessor::loadLibraryPreset(size_t index)
{
    std::string error;
    const auto preset = library.load(index, error);
    if (!preset)
        return error;
    applyPreset(*preset);
    presetKey = library.entries()[index].key;
    return {};
}

void SuperModelerProcessor::stepPreset(int delta)
{
    const auto count = library.entries().size();
    if (count == 0)
        return;
    const size_t step = delta > 0 ? 1 : count - 1; // modulo count
    const auto current = getCurrentPresetIndex();
    size_t next = current ? (*current + step) % count : (delta > 0 ? 0 : count - 1);
    // A file that no longer reads is skipped, not shown as an error while stepping.
    for (size_t tries = 0; tries < count; ++tries, next = (next + step) % count)
        if (loadLibraryPreset(next).isEmpty())
            return;
}

juce::String SuperModelerProcessor::saveUserPreset(const juce::String& name, const juce::String& category)
{
    std::string error;
    const auto index = library.save(makePreset(), name.trim().toStdString(), category.trim().toStdString(), error);
    if (!index)
        return error.empty() ? juce::String("the preset was saved but not found") : juce::String(error);
    presetName = library.entries()[*index].name;
    presetKey = library.entries()[*index].key;
    ++presetVersion;
    return {};
}

void SuperModelerProcessor::rescanPresets()
{
    library.rescan();
    ++presetVersion;
}

void SuperModelerProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    const auto json = sm::toJson(makePreset());
    destData.replaceAll(json.data(), json.size());
}

void SuperModelerProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    // State from M1 (parameter XML) is migrated to the block chain.
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
    {
        if (auto preset = migrateM1State(*xml))
            applyPreset(*preset);
        return;
    }

    std::string error;
    const std::string_view text(static_cast<const char*>(data), static_cast<size_t>(std::max(0, sizeInBytes)));
    if (auto preset = sm::fromJson(text, error))
    {
        applyPreset(*preset);
        // The state doesn't record where the sound came from; a library preset of the same name is
        // the best guess, so next/previous carry on from there.
        for (const auto& e : library.entries())
            if (e.name == presetName)
            {
                presetKey = e.key;
                break;
            }
        return;
    }
    DBG("SuperModeler: state not loaded: " << error);
}

std::optional<sm::Preset> SuperModelerProcessor::migrateM1State(const juce::XmlElement& xml)
{
    if (!xml.hasTagName("SuperModeler"))
        return std::nullopt;

    auto preset = defaultPreset();
    auto value = [&](const char* id, float fallback) {
        for (auto* p : xml.getChildWithTagNameIterator("PARAM"))
            if (p->getStringAttribute("id") == id)
                return static_cast<float>(p->getDoubleAttribute("value", fallback));
        return fallback;
    };
    preset.inputGainDb = value("input_gain", 0.0f);
    preset.outputGainDb = value("output_gain", -6.0f);

    auto set = [&](uint32_t slot, const char* param, float v) {
        const auto* ref = sm::chain::findBlock(preset.layout, slot);
        const auto info = sm::blocks::createBlock(ref->typeId)->getInfo();
        ref->store->set(static_cast<size_t>(info.indexOf(param)), v);
    };
    set(1, "threshold", value("gate_threshold", -96.0f));
    for (const char* knob : {"volume", "treble", "middle", "bass", "presence"})
        set(2, knob, value(("amp_" + std::string(knob)).c_str(), 5.0f));
    sm::chain::findBlock(preset.layout, 3)->store->enabled = value("cab_enabled", 1.0f) >= 0.5f;

    if (auto* cab = xml.getChildByName("CabImpulse"))
    {
        // ValueTree writes a binary property as the attribute "base64:<name>".
        juce::MemoryBlock block;
        if (block.fromBase64Encoding(cab->getStringAttribute("base64:samples")) && block.getSize() >= sizeof(float))
        {
            std::vector<float> samples(block.getSize() / sizeof(float));
            std::memcpy(samples.data(), block.getData(), samples.size() * sizeof(float));
            preset.impulses[3] = {std::move(samples), cab->getDoubleAttribute("sampleRate", 48000.0),
                                  cab->getStringAttribute("name").toStdString()};
        }
    }
    return preset;
}

juce::AudioProcessorEditor* SuperModelerProcessor::createEditor()
{
    return new SuperModelerEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SuperModelerProcessor();
}
