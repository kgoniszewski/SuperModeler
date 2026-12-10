// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "PluginProcessor.h"

#include <juce_audio_utils/juce_audio_utils.h>

#include <functional>
#include <memory>
#include <vector>

namespace look
{
class LookAndFeel;
}

/**
 * M4 editor (layout from the mockup):
 *  - header: preset < list > Save, preset menu, tuner, level meters
 *  - the chain: tiles to select, drag, switch on and off (the light) and right-click; + adds a block
 *  - the selected block's controls as knobs, with cab, host automation and in/out at the side
 */
class SuperModelerEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SuperModelerEditor(SuperModelerProcessor&);
    ~SuperModelerEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

    /** What is selected: a block, or an empty path of a split (to add a block into). */
    struct Selection
    {
        uint32_t slotId = 0;
        size_t node = 0;
        int path = -1;
        bool emptyPath = false;
    };

private:
    class ChainView;
    class ParameterPanel;
    class TunerView;
    class SidePanel;

    void timerCallback() override;
    void rebuild();
    void select(const Selection& s);
    void showAddMenu(const sm::ChainPosition& at, juce::Rectangle<int> screenArea);
    void showBlockMenu(const Selection& s, juce::Point<int> screenPosition);
    void showPresetMenu();
    void removeSelected();
    sm::ChainPosition positionAfter(const Selection& s) const;
    void loadPresetFile();
    void savePresetFile();
    void refreshPresetMenu();
    void saveToLibrary();
    void deleteFromLibrary();

    SuperModelerProcessor& processor;
    std::unique_ptr<look::LookAndFeel> lookAndFeel;
    Selection selection;
    int shownLayoutVersion = -1;

    std::unique_ptr<ChainView> chainView;
    juce::Viewport chainViewport;
    std::unique_ptr<ParameterPanel> panel;
    std::unique_ptr<SidePanel> side;
    std::unique_ptr<TunerView> tunerView;

    juce::TextButton previousPreset{"<"}, nextPreset{">"}, savePreset{"Save"}, presetOptions{"..."};
    juce::TextButton tunerButton{"Tuner"};
    juce::ComboBox presetMenu;
    int shownPresetVersion = -1;
    std::unique_ptr<juce::AlertWindow> dialog;
    std::unique_ptr<juce::FileChooser> presetChooser;

    // Meters: peak hold with a fall, in dBFS.
    float inputLevelDb = -100.0f, outputLevelDb = -100.0f;
    juce::Rectangle<int> meterArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SuperModelerEditor)
};
