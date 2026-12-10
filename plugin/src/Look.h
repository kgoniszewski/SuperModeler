// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/** Colours and control drawing of the M4 editor, after the editor mockup. */
namespace look
{
inline const juce::Colour background{0xff14161a}, header{0xff0e1013}, strip{0xff121418}, card{0xff1b1e23},
    control{0xff22262c}, border{0xff2e333b}, text{0xffe8e6e1}, dim{0xff9a968d}, accent{0xffe0a040},
    good{0xff5fae6e}, ampCard{0xff1e1a17}, ampFace{0xff221d19}, ampBorder{0xff3a2e27};

class LookAndFeel final : public juce::LookAndFeel_V4
{
public:
    LookAndFeel()
    {
        setColourScheme(getMidnightColourScheme());
        setColour(juce::ResizableWindow::backgroundColourId, background);
        setColour(juce::TextButton::buttonColourId, card);
        setColour(juce::TextButton::buttonOnColourId, accent.withAlpha(0.25f));
        setColour(juce::TextButton::textColourOffId, text);
        setColour(juce::TextButton::textColourOnId, accent);
        setColour(juce::ComboBox::backgroundColourId, card);
        setColour(juce::ComboBox::outlineColourId, border);
        setColour(juce::ComboBox::textColourId, text);
        setColour(juce::ComboBox::arrowColourId, dim);
        setColour(juce::PopupMenu::backgroundColourId, card);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, accent.withAlpha(0.3f));
        setColour(juce::PopupMenu::textColourId, text);
        setColour(juce::PopupMenu::headerTextColourId, dim);
        setColour(juce::Label::textColourId, text);
        setColour(juce::Slider::textBoxTextColourId, dim);
        setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour(juce::Slider::trackColourId, accent);
        setColour(juce::Slider::backgroundColourId, border);
        setColour(juce::Slider::thumbColourId, text);
        setColour(juce::ToggleButton::textColourId, text);
        setColour(juce::ToggleButton::tickColourId, accent);
        setColour(juce::TextEditor::backgroundColourId, control);
        setColour(juce::TextEditor::outlineColourId, border);
        setColour(juce::AlertWindow::backgroundColourId, card);
    }

    /** Knob: a 270° track, the value as an accent arc, a dark cap and a light pointer. */
    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height, float position, float startAngle,
                          float endAngle, juce::Slider& slider) override
    {
        const auto bounds = juce::Rectangle<int>(x, y, width, height).toFloat().reduced(4.0f);
        const float radius = std::min(bounds.getWidth(), bounds.getHeight()) / 2.0f;
        const auto centre = bounds.getCentre();
        const float stroke = std::max(3.0f, radius * 0.12f);
        const float arcRadius = radius - stroke / 2.0f;
        const float angle = startAngle + position * (endAngle - startAngle);
        const auto trackColour = slider.findColour(juce::Slider::rotarySliderOutlineColourId);
        const auto valueColour = slider.findColour(juce::Slider::rotarySliderFillColourId);

        juce::Path track;
        track.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, endAngle, true);
        g.setColour(trackColour);
        g.strokePath(track, juce::PathStrokeType(stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        if (position > 0.0f)
        {
            juce::Path value;
            value.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, angle, true);
            g.setColour(slider.isEnabled() ? valueColour : dim);
            g.strokePath(value, juce::PathStrokeType(stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        const float cap = radius * 0.74f;
        g.setColour(juce::Colour(0xff0f0d0c));
        g.fillEllipse(centre.x - cap, centre.y - cap, cap * 2.0f, cap * 2.0f);
        g.setColour(trackColour.brighter(0.2f));
        g.drawEllipse(centre.x - cap, centre.y - cap, cap * 2.0f, cap * 2.0f, 1.5f);
        const float face = cap * 0.84f;
        g.setColour(juce::Colour(0xff2b2420));
        g.fillEllipse(centre.x - face, centre.y - face, face * 2.0f, face * 2.0f);

        juce::Path pointer;
        pointer.addRoundedRectangle(-stroke * 0.35f, -cap * 0.95f, stroke * 0.7f, cap * 0.62f, stroke * 0.35f);
        g.setColour(juce::Colour(0xfff1ece4));
        g.fillPath(pointer, juce::AffineTransform::rotation(angle).translated(centre));
    }

    /** Bars (input and output gain): a rounded track with the value filled from the left. */
    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height, float sliderPos, float minPos,
                          float maxPos, juce::Slider::SliderStyle style, juce::Slider& slider) override
    {
        if (style != juce::Slider::LinearBar)
        {
            LookAndFeel_V4::drawLinearSlider(g, x, y, width, height, sliderPos, minPos, maxPos, style, slider);
            return;
        }
        const auto r = juce::Rectangle<int>(x, y, width, height).toFloat();
        g.setColour(control);
        g.fillRoundedRectangle(r, 6.0f);
        g.setColour(slider.findColour(juce::Slider::trackColourId));
        g.fillRoundedRectangle(r.withRight(std::max(r.getX() + 6.0f, sliderPos)), 6.0f);
        g.setColour(border);
        g.drawRoundedRectangle(r.reduced(0.5f), 6.0f, 1.0f);
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour& colour, bool over,
                              bool down) override
    {
        const auto r = button.getLocalBounds().toFloat().reduced(0.5f);
        auto fill = button.getToggleState() ? button.findColour(juce::TextButton::buttonOnColourId) : colour;
        if (down)
            fill = fill.brighter(0.12f);
        else if (over)
            fill = fill.brighter(0.06f);
        g.setColour(fill);
        g.fillRoundedRectangle(r, 7.0f);
        g.setColour(button.getToggleState() ? accent : border);
        g.drawRoundedRectangle(r, 7.0f, 1.0f);
    }

    void drawComboBox(juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box) override
    {
        const auto r = juce::Rectangle<int>(width, height).toFloat().reduced(0.5f);
        g.setColour(box.findColour(juce::ComboBox::backgroundColourId));
        g.fillRoundedRectangle(r, 7.0f);
        g.setColour(box.hasKeyboardFocus(false) ? accent : border);
        g.drawRoundedRectangle(r, 7.0f, 1.0f);
        juce::Path arrow;
        const float ax = static_cast<float>(width) - 18.0f, ay = static_cast<float>(height) / 2.0f;
        arrow.addTriangle(ax - 4.0f, ay - 2.0f, ax + 4.0f, ay - 2.0f, ax, ay + 3.0f);
        g.setColour(dim);
        g.fillPath(arrow);
    }

    juce::Font getComboBoxFont(juce::ComboBox&) override { return juce::FontOptions(14.0f, juce::Font::bold); }
};
} // namespace look
