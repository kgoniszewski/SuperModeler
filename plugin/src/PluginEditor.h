// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "PluginProcessor.h"

#include <juce_audio_utils/juce_audio_utils.h>

#include <functional>
#include <memory>
#include <vector>

/**
 * M2 editor, generated from the block descriptions:
 *  - a chain view (blocks in series, A/B splits as two rows) with add, remove, move and split
 *  - a panel with a control for every parameter of the selected block
 * The final hand-designed editor arrives in M4.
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

    void timerCallback() override;
    void rebuild();
    void select(const Selection& s);
    void showAddMenu();
    void moveSelected(int direction);
    void updateButtons();
    sm::ChainPosition insertPosition() const;
    void loadPresetFile();
    void savePresetFile();
    void refreshPresetMenu();
    void saveToLibrary();
    void deleteFromLibrary();

    SuperModelerProcessor& processor;
    juce::LookAndFeel_V4 lookAndFeel;
    Selection selection;
    int shownLayoutVersion = -1;

    std::unique_ptr<ChainView> chainView;
    std::unique_ptr<ParameterPanel> panel;
    std::unique_ptr<TunerView> tunerView;
    juce::TextButton tunerButton{"Tuner"};
    juce::TextButton addButton{"Add block"}, removeButton{"Remove"}, leftButton{"<"}, rightButton{">"},
        splitButton{"Add split"}, unsplitButton{"Remove split"};
    juce::TextButton loadPresetButton{"Import..."}, savePresetButton{"Export..."};
    juce::TextButton previousPreset{"<"}, nextPreset{">"}, savePreset{"Save..."}, deletePreset{"Delete"};
    juce::ToggleButton favouriteToggle{"Favourite"};
    juce::ComboBox presetMenu;
    int shownPresetVersion = -1;
    std::unique_ptr<juce::AlertWindow> dialog;
    juce::ToggleButton blindToggle{"Blind"};
    std::unique_ptr<juce::FileChooser> presetChooser;
    juce::Slider inputSlider, outputSlider;
    juce::Label inputLabel{{}, "Input"}, outputLabel{{}, "Output"};
    std::unique_ptr<juce::SliderParameterAttachment> inputAttachment, outputAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SuperModelerEditor)
};
