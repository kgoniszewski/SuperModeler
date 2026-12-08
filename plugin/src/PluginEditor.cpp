// SPDX-License-Identifier: GPL-3.0-only
#include "PluginEditor.h"

SuperModelerEditor::SuperModelerEditor(SuperModelerProcessor& p)
    : AudioProcessorEditor(p), processor(p), parameterEditor(p)
{
    addAndMakeVisible(parameterEditor);

    cabLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(cabLabel);

    loadButton.onClick = [this] { chooseImpulseFile(); };
    addAndMakeVisible(loadButton);

    builtInButton.onClick = [this] { processor.useBuiltInImpulse(); };
    addAndMakeVisible(builtInButton);

    timerCallback();
    startTimerHz(4);
    setResizable(true, false);
    setSize(std::max(parameterEditor.getWidth(), 480), parameterEditor.getHeight() + barHeight);
}

void SuperModelerEditor::paint(juce::Graphics& g)
{
    g.fillAll(getLookAndFeel().findColour(juce::ResizableWindow::backgroundColourId));
}

void SuperModelerEditor::resized()
{
    auto area = getLocalBounds();
    auto bar = area.removeFromTop(barHeight).reduced(6, 4);
    builtInButton.setBounds(bar.removeFromRight(80));
    bar.removeFromRight(6);
    loadButton.setBounds(bar.removeFromRight(100));
    cabLabel.setBounds(bar);
    parameterEditor.setBounds(area);
}

void SuperModelerEditor::timerCallback()
{
    const auto text = "Cab IR: " + processor.getImpulseName();
    if (cabLabel.getText() != text)
        cabLabel.setText(text, juce::dontSendNotification);
}

void SuperModelerEditor::chooseImpulseFile()
{
    chooser = std::make_unique<juce::FileChooser>("Load a cabinet impulse response",
                                                  juce::File::getSpecialLocation(juce::File::userHomeDirectory),
                                                  "*.wav;*.aif;*.aiff;*.flac");
    const auto mode = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
    chooser->launchAsync(mode, [this](const juce::FileChooser& fc) {
        const auto file = fc.getResult();
        if (file == juce::File())
            return;
        const auto error = processor.loadImpulseFile(file);
        if (error.isNotEmpty())
            juce::AlertWindow::showAsync(juce::MessageBoxOptions()
                                             .withIconType(juce::MessageBoxIconType::WarningIcon)
                                             .withTitle("Load IR")
                                             .withMessage(error)
                                             .withButton("OK", 1),
                                         nullptr);
        timerCallback();
    });
}
