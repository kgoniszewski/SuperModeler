// SPDX-License-Identifier: GPL-3.0-only
#include "PluginEditor.h"

namespace
{
const juce::Colour background{0xff1b1d21}, panelColour{0xff24272d}, textColour{0xffe6e6e6},
    dimText{0xff8a8f98}, accent{0xffe0a040};

juce::Colour categoryColour(sm::BlockCategory c)
{
    switch (c)
    {
    case sm::BlockCategory::Amp: return juce::Colour(0xffc0543c);
    case sm::BlockCategory::Cab: return juce::Colour(0xff9a6b3c);
    case sm::BlockCategory::Dynamics: return juce::Colour(0xff4c8c5a);
    case sm::BlockCategory::Drive: return juce::Colour(0xffc79a2e);
    case sm::BlockCategory::Eq: return juce::Colour(0xff5a7fb0);
    case sm::BlockCategory::Modulation: return juce::Colour(0xff8a5ab0);
    case sm::BlockCategory::Delay: return juce::Colour(0xff3c8fa0);
    case sm::BlockCategory::Reverb: return juce::Colour(0xff3c6fa0);
    case sm::BlockCategory::Utility: break;
    }
    return juce::Colour(0xff6a707a);
}

sm::BlockInfo infoFor(const std::string& typeId)
{
    const auto block = sm::blocks::createBlock(typeId);
    return block ? block->getInfo() : sm::BlockInfo{};
}

/** In blind mode a block is shown by its category only, so a listener can't tell the model. */
juce::String displayName(const sm::BlockInfo& info, bool blind)
{
    if (!blind || info.typeId == sm::blocks::mixerTypeId)
        return info.name;
    return sm::toString(info.category);
}
} // namespace

// ---- Chain view ------------------------------------------------------------------------------

/**
 * The chain as tiles. A block is dragged to another place: a gap opens where it would land and the
 * blocks after it move on, animated. Esc or letting go outside the view cancels.
 */
class SuperModelerEditor::ChainView final : public juce::Component, private juce::Timer
{
public:
    std::function<void(const Selection&)> onSelect;
    std::function<void(uint32_t, bool)> onToggle;
    std::function<void(uint32_t, const sm::ChainPosition&)> onMove;
    bool blind = false;

    ChainView() { setWantsKeyboardFocus(true); }

    void setLayout(const sm::ChainLayout& newLayout, const Selection& sel)
    {
        layout = newLayout;
        selection = sel;
        if (!dragging)
            layoutTiles(layout);
        repaint();
    }

    bool isDragging() const noexcept { return dragging; }

    void setSelection(const Selection& sel)
    {
        selection = sel;
        repaint();
    }

    void resized() override
    {
        if (!dragging)
            layoutTiles(layout);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(panelColour);
        for (const auto& box : splitBoxes)
        {
            g.setColour(dimText.withAlpha(0.6f));
            g.drawRoundedRectangle(box.toFloat().reduced(1.0f), 6.0f, 1.0f);
        }
        if (tiles.empty())
        {
            g.setColour(dimText);
            g.drawText("Empty chain: use Add block", getLocalBounds(), juce::Justification::centred);
        }
        for (const auto& t : tiles)
        {
            if (dragging && t.slotId == pressedSlot)
                paintGap(g, t);
            else
                paintTile(g, t);
        }
        if (dragging)
            for (const auto& t : tiles)
                if (t.slotId == pressedSlot)
                {
                    // The block under the mouse, lifted.
                    auto lifted = t;
                    lifted.shown = t.bounds.toFloat().withPosition((dragPosition - grabOffset).toFloat());
                    g.setColour(juce::Colours::black.withAlpha(0.4f));
                    g.fillRoundedRectangle(lifted.shown.translated(0.0f, 5.0f), 6.0f);
                    paintTile(g, lifted);
                }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        pressedSlot = 0;
        for (const auto& t : tiles)
            if (t.bounds.contains(e.getPosition()))
            {
                if (t.slotId != 0 && ledBounds(t).contains(e.getPosition()))
                {
                    onToggle(t.slotId, !t.enabled);
                    return;
                }
                onSelect(t.selection);
                if (t.slotId != 0 && !t.mixer) // splits keep their mixer
                {
                    pressedSlot = t.slotId;
                    grabOffset = e.getPosition() - t.bounds.getPosition();
                }
                return;
            }
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (pressedSlot == 0)
            return;
        if (!dragging)
        {
            if (e.getDistanceFromDragStart() < 5) // a click only selects
                return;
            dragging = true;
            dragLayout = layout;
            layoutTiles(dragLayout); // geometry the drop targets are measured against
            targetTiles = tiles;
            targetBoxes = splitBoxes;
            targetSplitNodes = splitNodes;
            targetNodeCentres = nodeCentres;
            grabKeyboardFocus();
        }
        dragPosition = e.getPosition();
        dropTarget = targetAt(dragPosition);
        // Show the chain as it would be after the drop, the block's place left as a gap.
        auto preview = dragLayout;
        if (!dropTarget || !sm::chain::move(preview, pressedSlot, *dropTarget))
            preview = dragLayout;
        layoutTiles(preview);
        repaint();
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (!dragging)
            return;
        const auto target = getLocalBounds().contains(e.getPosition()) ? dropTarget : std::nullopt;
        const auto slot = pressedSlot;
        endDrag();
        if (target)
            onMove(slot, *target);
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (dragging && key == juce::KeyPress::escapeKey)
        {
            endDrag();
            return true;
        }
        return false;
    }

private:
    struct Tile
    {
        juce::Rectangle<int> bounds;   // where the tile belongs (hit testing)
        juce::Rectangle<float> shown;  // where it is drawn, gliding towards bounds
        uint32_t slotId = 0; // 0: an empty path placeholder
        juce::String name;
        juce::Colour colour;
        bool enabled = true;
        bool mixer = false;
        Selection selection;
    };

    static juce::Rectangle<int> ledBounds(const Tile& t) { return {t.bounds.getX() + 8, t.bounds.getY() + 8, 12, 12}; }

    void endDrag()
    {
        dragging = false;
        pressedSlot = 0;
        dropTarget.reset();
        layoutTiles(layout);
        repaint();
    }

    /** Where a block let go at `p` lands, in the layout as it was when the drag began. */
    std::optional<sm::ChainPosition> targetAt(juce::Point<int> p) const
    {
        for (size_t b = 0; b < targetBoxes.size(); ++b)
            if (targetBoxes[b].contains(p))
            {
                const size_t node = targetSplitNodes[b];
                const int path = p.y < targetBoxes[b].getCentreY() ? 0 : 1;
                size_t index = 0;
                for (const auto& t : targetTiles)
                    if (t.slotId != 0 && !t.mixer && t.selection.node == node && t.selection.path == path
                        && t.bounds.getCentreX() < p.x)
                        ++index;
                return sm::ChainPosition{node, path, index};
            }
        size_t node = 0;
        while (node < targetNodeCentres.size() && targetNodeCentres[node] < p.x)
            ++node;
        return sm::ChainPosition{node, -1, 0};
    }

    void paintGap(juce::Graphics& g, const Tile& t) const
    {
        const auto r = t.shown.reduced(1.0f);
        g.setColour(accent.withAlpha(0.08f));
        g.fillRoundedRectangle(r, 6.0f);
        const float dashes[] = {5.0f, 4.0f};
        juce::Path outline;
        outline.addRoundedRectangle(r, 6.0f);
        juce::PathStrokeType(1.5f).createDashedStroke(outline, outline, dashes, 2);
        g.setColour(accent);
        g.fillPath(outline);
    }

    void timerCallback() override
    {
        bool moving = false;
        for (auto& t : tiles)
        {
            const auto target = t.bounds.toFloat();
            const auto d = target.getPosition() - t.shown.getPosition();
            if (std::abs(d.x) + std::abs(d.y) < 0.5f)
                t.shown = target;
            else
            {
                t.shown = target.withPosition(t.shown.getPosition() + d * 0.35f);
                moving = true;
            }
        }
        repaint();
        if (!moving)
            stopTimer();
    }

    void paintTile(juce::Graphics& g, const Tile& t) const
    {
        const bool selected = (t.slotId != 0 && t.slotId == selection.slotId)
                              || (t.slotId == 0 && selection.emptyPath && selection.node == t.selection.node
                                  && selection.path == t.selection.path);
        const auto r = t.shown;
        if (t.slotId == 0)
        {
            g.setColour(dimText.withAlpha(selected ? 0.9f : 0.4f));
            const float dashes[] = {4.0f, 4.0f};
            juce::Path outline;
            outline.addRoundedRectangle(r.reduced(1.0f), 6.0f);
            juce::PathStrokeType(1.0f).createDashedStroke(outline, outline, dashes, 2);
            g.fillPath(outline);
            g.drawText(t.name, r.toNearestInt(), juce::Justification::centred);
            return;
        }

        g.setColour(t.colour.withAlpha(t.enabled ? 1.0f : 0.35f));
        g.fillRoundedRectangle(r, 6.0f);
        if (selected)
        {
            g.setColour(accent);
            g.drawRoundedRectangle(r.reduced(1.0f), 6.0f, 2.5f);
        }
        if (!t.mixer)
        {
            g.setColour(t.enabled ? juce::Colours::red.brighter(0.4f) : juce::Colours::black.withAlpha(0.5f));
            g.fillEllipse(r.getX() + 8.0f, r.getY() + 8.0f, 12.0f, 12.0f);
        }
        g.setColour(textColour.withAlpha(t.enabled ? 1.0f : 0.6f));
        g.setFont(juce::FontOptions(13.0f));
        g.drawFittedText(t.name, r.toNearestInt().reduced(6, 4).withTrimmedTop(16), juce::Justification::centred, 2);
    }

    Tile blockTile(const sm::ChainBlockRef& ref, size_t node, int path) const
    {
        const auto info = infoFor(ref.typeId);
        Tile t;
        t.slotId = ref.slotId;
        t.name = displayName(info, blind);
        t.colour = categoryColour(info.category);
        t.enabled = ref.store->enabled.load();
        t.mixer = ref.typeId == sm::blocks::mixerTypeId;
        t.selection = {ref.slotId, node, path, false};
        return t;
    }

    void layoutTiles(const sm::ChainLayout& chain)
    {
        std::map<uint32_t, juce::Rectangle<float>> previous;
        for (const auto& t : tiles)
            if (t.slotId != 0)
                previous[t.slotId] = t.shown;
        tiles.clear();
        splitBoxes.clear();
        splitNodes.clear();
        nodeCentres.clear();
        constexpr int tileW = 96, tileH = 64, gap = 10;
        const int midY = getHeight() / 2;
        int x = gap;

        for (size_t n = 0; n < chain.nodes.size(); ++n)
        {
            const auto& node = chain.nodes[n];
            if (node.kind == sm::ChainNode::Kind::Block)
            {
                auto t = blockTile(node.block, n, -1);
                t.bounds = {x, midY - tileH / 2, tileW, tileH};
                tiles.push_back(t);
                nodeCentres.push_back(t.bounds.getCentreX());
                x += tileW + gap;
                continue;
            }

            const int boxX = x;
            x += gap / 2;
            const size_t longest = std::max<size_t>({node.pathA.size(), node.pathB.size(), 1});
            for (int p = 0; p < 2; ++p)
            {
                const auto& path = p == 0 ? node.pathA : node.pathB;
                const int y = p == 0 ? midY - tileH - gap / 2 : midY + gap / 2;
                int px = x;
                if (path.empty())
                {
                    Tile t;
                    t.name = p == 0 ? "Path A: empty" : "Path B: empty";
                    t.selection = {0, n, p, true};
                    t.bounds = {px, y, tileW, tileH};
                    tiles.push_back(t);
                }
                for (const auto& ref : path)
                {
                    auto t = blockTile(ref, n, p);
                    t.bounds = {px, y, tileW, tileH};
                    tiles.push_back(t);
                    px += tileW + gap;
                }
            }
            x += static_cast<int>(longest) * (tileW + gap);
            auto mixer = blockTile(node.mixer, n, -1);
            mixer.bounds = {x, midY - tileH / 2, 60, tileH};
            tiles.push_back(mixer);
            x += 60 + gap / 2;
            splitBoxes.push_back({boxX, midY - tileH - gap, x - boxX, 2 * tileH + 2 * gap});
            splitNodes.push_back(n);
            nodeCentres.push_back(splitBoxes.back().getCentreX());
            x += gap;
        }
        // Tiles glide from where they were drawn to their new place.
        bool animate = false;
        for (auto& t : tiles)
        {
            const auto it = t.slotId != 0 ? previous.find(t.slotId) : previous.end();
            t.shown = it != previous.end() ? it->second : t.bounds.toFloat();
            animate = animate || t.shown != t.bounds.toFloat();
        }
        if (animate)
            startTimerHz(60);
        setSize(std::max(x, getParentWidth()), getHeight());
    }

    sm::ChainLayout layout;
    Selection selection;
    std::vector<Tile> tiles;
    std::vector<juce::Rectangle<int>> splitBoxes;
    std::vector<size_t> splitNodes; // the node of each split box
    std::vector<int> nodeCentres;   // x of the middle of each top-level node

    // Dragging.
    uint32_t pressedSlot = 0;
    bool dragging = false;
    juce::Point<int> grabOffset, dragPosition;
    sm::ChainLayout dragLayout; // the chain when the drag began
    std::vector<Tile> targetTiles;
    std::vector<juce::Rectangle<int>> targetBoxes;
    std::vector<size_t> targetSplitNodes;
    std::vector<int> targetNodeCentres;
    std::optional<sm::ChainPosition> dropTarget;
};

// ---- Parameter panel -------------------------------------------------------------------------

class SuperModelerEditor::ParameterPanel final : public juce::Component
{
public:
    explicit ParameterPanel(SuperModelerProcessor& p) : processor(p)
    {
        loadIr.onClick = [this] { chooseImpulseFile(); };
        builtIn.onClick = [this] {
            processor.useBuiltInImpulse(slotId);
            refresh();
        };
        for (auto* c : {&title, &irName})
        {
            c->setColour(juce::Label::textColourId, textColour);
            addChildComponent(c);
        }
        title.setFont(juce::FontOptions(16.0f, juce::Font::bold));
        addChildComponent(loadIr);
        addChildComponent(builtIn);
    }

    void show(uint32_t newSlot)
    {
        slotId = newSlot;
        controls.clear();
        const auto* ref = sm::chain::findBlock(processor.getLayout(), slotId);
        isCab = ref != nullptr && ref->typeId == "cab.ir";
        title.setVisible(ref != nullptr);
        loadIr.setVisible(isCab);
        builtIn.setVisible(isCab);
        irName.setVisible(isCab);
        if (ref == nullptr)
        {
            resized();
            repaint();
            return;
        }

        info = infoFor(ref->typeId);
        store = ref->store;
        title.setText(displayName(info, processor.isBlindMode()), juce::dontSendNotification);
        for (size_t i = 0; i < info.parameters.size(); ++i)
            controls.push_back(makeControl(static_cast<int>(i)));
        refresh();
        resized();
        repaint();
    }

    /** Follows host automation and other changes. */
    void refresh()
    {
        if (!store)
            return;
        for (auto& c : controls)
        {
            const float v = store->get(static_cast<size_t>(c->index));
            if (c->slider && !c->slider->isMouseButtonDown())
                c->slider->setValue(v, juce::dontSendNotification);
            if (c->combo)
                c->combo->setSelectedItemIndex(static_cast<int>(v), juce::dontSendNotification);
            if (c->toggle)
                c->toggle->setToggleState(v >= 0.5f, juce::dontSendNotification);
        }
        if (isCab)
            irName.setText("IR: " + processor.getImpulseName(slotId), juce::dontSendNotification);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(panelColour.darker(0.15f));
        if (!store)
        {
            g.setColour(dimText);
            g.drawText("Select a block to edit it", getLocalBounds(), juce::Justification::centred);
        }
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(10);
        auto top = area.removeFromTop(26);
        title.setBounds(top.removeFromLeft(220));
        if (isCab)
        {
            builtIn.setBounds(top.removeFromRight(80));
            top.removeFromRight(6);
            loadIr.setBounds(top.removeFromRight(100));
            top.removeFromRight(10);
            irName.setBounds(top);
        }
        area.removeFromTop(6);

        constexpr int w = 92;
        int x = area.getX();
        for (auto& c : controls)
        {
            juce::Rectangle<int> cell{x, area.getY(), w, area.getHeight()};
            c->label.setBounds(cell.removeFromBottom(20));
            if (c->slider)
                c->slider->setBounds(cell);
            if (c->combo)
                c->combo->setBounds(cell.withSizeKeepingCentre(w - 6, 26));
            if (c->toggle)
                c->toggle->setBounds(cell.withSizeKeepingCentre(w - 6, 26));
            x += w + 6;
        }
    }

private:
    struct Control
    {
        int index = 0;
        juce::Label label;
        std::unique_ptr<juce::Slider> slider;
        std::unique_ptr<juce::ComboBox> combo;
        std::unique_ptr<juce::ToggleButton> toggle;
    };

    std::unique_ptr<Control> makeControl(int index)
    {
        auto c = std::make_unique<Control>();
        c->index = index;
        const auto spec = info.parameters[static_cast<size_t>(index)];
        c->label.setText(spec.name, juce::dontSendNotification);
        c->label.setJustificationType(juce::Justification::centred);
        c->label.setColour(juce::Label::textColourId, dimText);
        addAndMakeVisible(c->label);

        auto* control = processor.controlFor(slotId, index);
        auto begin = [control] {
            if (control)
                control->beginChangeGesture();
        };
        auto end = [control] {
            if (control)
                control->endChangeGesture();
        };
        const uint32_t slot = slotId;

        switch (spec.curve)
        {
        case sm::ParameterCurve::Choice:
        {
            c->combo = std::make_unique<juce::ComboBox>();
            for (size_t i = 0; i < spec.choices.size(); ++i)
                c->combo->addItem(spec.choices[i], static_cast<int>(i) + 1);
            c->combo->onChange = [this, slot, index, begin, end, box = c->combo.get()] {
                begin();
                processor.setBlockParameter(slot, index, static_cast<float>(box->getSelectedItemIndex()));
                end();
            };
            addAndMakeVisible(*c->combo);
            break;
        }
        case sm::ParameterCurve::Toggle:
        {
            c->toggle = std::make_unique<juce::ToggleButton>(spec.name);
            c->toggle->onClick = [this, slot, index, begin, end, button = c->toggle.get()] {
                begin();
                processor.setBlockParameter(slot, index, button->getToggleState() ? 1.0f : 0.0f);
                end();
            };
            addAndMakeVisible(*c->toggle);
            break;
        }
        case sm::ParameterCurve::Linear:
        case sm::ParameterCurve::Logarithmic:
        {
            auto s = std::make_unique<juce::Slider>(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow);
            s->setRange(spec.minValue, spec.maxValue);
            s->setDoubleClickReturnValue(true, spec.defaultValue);
            s->setColour(juce::Slider::rotarySliderFillColourId, accent);
            s->setTextBoxStyle(juce::Slider::TextBoxBelow, false, 80, 18);
            // Knob travel follows the parameter's own curve.
            s->setNormalisableRange({spec.minValue, spec.maxValue,
                                     [spec](double, double, double n) { return static_cast<double>(spec.fromNormalised(static_cast<float>(n))); },
                                     [spec](double, double, double v) { return static_cast<double>(spec.toNormalised(static_cast<float>(v))); }});
            s->textFromValueFunction = [spec](double v) { return juce::String(spec.toText(static_cast<float>(v))); };
            s->valueFromTextFunction = [](const juce::String& t) { return t.getDoubleValue(); };
            s->onDragStart = begin;
            s->onDragEnd = end;
            s->onValueChange = [this, slot, index, slider = s.get()] {
                processor.setBlockParameter(slot, index, static_cast<float>(slider->getValue()));
            };
            c->slider = std::move(s);
            addAndMakeVisible(*c->slider);
            break;
        }
        }
        return c;
    }

    void chooseImpulseFile()
    {
        chooser = std::make_unique<juce::FileChooser>("Load a cabinet impulse response",
                                                      juce::File::getSpecialLocation(juce::File::userHomeDirectory),
                                                      "*.wav;*.aif;*.aiff;*.flac");
        const auto mode = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
        juce::Component::SafePointer<ParameterPanel> safe(this);
        const uint32_t slot = slotId;
        chooser->launchAsync(mode, [safe, slot](const juce::FileChooser& fc) {
            if (safe == nullptr || fc.getResult() == juce::File())
                return;
            const auto error = safe->processor.loadImpulseFile(slot, fc.getResult());
            if (error.isNotEmpty())
                juce::AlertWindow::showAsync(juce::MessageBoxOptions()
                                                 .withIconType(juce::MessageBoxIconType::WarningIcon)
                                                 .withTitle("Load IR")
                                                 .withMessage(error)
                                                 .withButton("OK", 1),
                                             nullptr);
            safe->refresh();
        });
    }

    SuperModelerProcessor& processor;
    uint32_t slotId = 0;
    sm::BlockInfo info;
    std::shared_ptr<sm::ParameterStore> store;
    std::vector<std::unique_ptr<Control>> controls;
    bool isCab = false;
    juce::Label title, irName;
    juce::TextButton loadIr{"Load IR..."}, builtIn{"Built-in"};
    std::unique_ptr<juce::FileChooser> chooser;
};

// ---- Tuner -------------------------------------------------------------------------------------

/** Note, cents meter and frequency; covers the chain and panel while the tuner is on. */
class SuperModelerEditor::TunerView final : public juce::Component, private juce::Timer
{
public:
    explicit TunerView(SuperModelerProcessor& p) : processor(p)
    {
        mute.setToggleState(processor.doesTunerMute(), juce::dontSendNotification);
        mute.onClick = [this] { processor.setTunerMutes(mute.getToggleState()); };
        addAndMakeVisible(mute);

        reference.setRange(430.0, 450.0, 1.0);
        reference.setValue(processor.tunerReference, juce::dontSendNotification);
        reference.setSliderStyle(juce::Slider::IncDecButtons);
        reference.setTextBoxStyle(juce::Slider::TextBoxLeft, false, 60, 24);
        reference.setTextValueSuffix(" Hz");
        reference.onValueChange = [this] { processor.tunerReference = reference.getValue(); };
        referenceLabel.setColour(juce::Label::textColourId, dimText);
        addAndMakeVisible(reference);
        addAndMakeVisible(referenceLabel);
    }

    void visibilityChanged() override
    {
        if (isVisible())
        {
            processor.setTunerActive(true);
            startTimerHz(30);
        }
        else
        {
            processor.setTunerActive(false);
            stopTimer();
        }
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(panelColour);
        auto area = getLocalBounds().reduced(20);
        area.removeFromBottom(40);

        const bool hasPitch = shownFrequency > 0.0;
        const auto note = sm::dsp::Note::fromFrequency(hasPitch ? shownFrequency : 440.0, processor.tunerReference);
        const float cents = static_cast<float>(smoothedCents);
        const bool inTune = hasPitch && std::abs(cents) < 3.0f;

        // Note name.
        auto top = area.removeFromTop(area.getHeight() / 2);
        g.setColour(hasPitch ? (inTune ? juce::Colour(0xff5fae6e) : textColour) : dimText);
        g.setFont(juce::FontOptions(std::min(96.0f, static_cast<float>(top.getHeight()) * 0.8f), juce::Font::bold));
        g.drawText(hasPitch ? juce::String(note.name()) : juce::String("-"), top, juce::Justification::centred);
        g.setFont(juce::FontOptions(16.0f));
        g.setColour(dimText);
        if (hasPitch)
            g.drawText(juce::String(note.octave()), top.withTrimmedLeft(top.getWidth() / 2 + 60),
                       juce::Justification::centredLeft);

        // Cents meter, -50..+50.
        auto meter = area.removeFromTop(48).withSizeKeepingCentre(std::min(560, area.getWidth()), 48);
        const auto line = meter.withHeight(4).withY(meter.getCentreY() - 2).toFloat();
        g.setColour(juce::Colour(0xff3a3f48));
        g.fillRoundedRectangle(line, 2.0f);
        for (int c = -50; c <= 50; c += 10)
        {
            const float x = line.getX() + line.getWidth() * static_cast<float>(c + 50) / 100.0f;
            const float h = c == 0 ? 36.0f : 16.0f;
            g.fillRect(x - 1.0f, line.getCentreY() - h / 2, 2.0f, h);
        }
        if (hasPitch)
        {
            const float x = line.getX() + line.getWidth() * (std::clamp(cents, -50.0f, 50.0f) + 50.0f) / 100.0f;
            g.setColour(inTune ? juce::Colour(0xff5fae6e) : accent);
            g.fillRoundedRectangle(x - 3.0f, static_cast<float>(meter.getY()), 6.0f, static_cast<float>(meter.getHeight()), 3.0f);
        }

        g.setColour(dimText);
        g.setFont(juce::FontOptions(14.0f));
        const auto info = hasPitch ? juce::String(cents >= 0.0f ? "+" : "") + juce::String(cents, 1) + " cents   "
                                         + juce::String(shownFrequency, 1) + " Hz"
                                   : juce::String("Play a single string");
        g.drawText(info, area.removeFromTop(36), juce::Justification::centred);
    }

    void resized() override
    {
        auto bottom = getLocalBounds().reduced(20).removeFromBottom(30);
        mute.setBounds(bottom.removeFromLeft(140));
        reference.setBounds(bottom.removeFromRight(140));
        referenceLabel.setBounds(bottom.removeFromRight(40));
    }

private:
    void timerCallback() override
    {
        const auto r = processor.getTunerReading();
        if (r.frequency > 0.0f)
        {
            const auto note = sm::dsp::Note::fromFrequency(r.frequency, processor.tunerReference);
            // A new note jumps; the same note glides, so the needle is steady but quick.
            if (note.midi != shownMidi || silentFrames > 0)
                smoothedCents = note.cents;
            else
                smoothedCents += 0.35 * (note.cents - smoothedCents);
            shownMidi = note.midi;
            shownFrequency = r.frequency;
            silentFrames = 0;
        }
        else if (++silentFrames > 15) // hold the last note half a second as the string decays
            shownFrequency = 0.0;
        repaint();
    }

    SuperModelerProcessor& processor;
    juce::ToggleButton mute{"Mute output"};
    juce::Slider reference;
    juce::Label referenceLabel{{}, "A4 ="};
    double shownFrequency = 0.0, smoothedCents = 0.0;
    int shownMidi = -1, silentFrames = 0;
};

// ---- Editor ----------------------------------------------------------------------------------

SuperModelerEditor::SuperModelerEditor(SuperModelerProcessor& p) : AudioProcessorEditor(p), processor(p)
{
    lookAndFeel.setColourScheme(juce::LookAndFeel_V4::getMidnightColourScheme());
    setLookAndFeel(&lookAndFeel);

    chainView = std::make_unique<ChainView>();
    chainView->onSelect = [this](const Selection& s) { select(s); };
    chainView->onToggle = [this](uint32_t slot, bool on) {
        processor.setBlockEnabled(slot, on);
        chainView->setLayout(processor.getLayout(), selection);
    };
    chainView->onMove = [this](uint32_t slot, const sm::ChainPosition& to) {
        processor.moveBlock(slot, to);
        rebuild();
    };
    addAndMakeVisible(*chainView);

    panel = std::make_unique<ParameterPanel>(processor);
    addAndMakeVisible(*panel);

    tunerView = std::make_unique<TunerView>(processor);
    addChildComponent(*tunerView);
    tunerButton.setClickingTogglesState(true);
    tunerButton.setColour(juce::TextButton::buttonOnColourId, accent.darker(0.3f));
    tunerButton.setTooltip("Tune up; the output is muted while the tuner is open");
    tunerButton.onClick = [this] {
        const bool on = tunerButton.getToggleState();
        tunerView->setVisible(on);
        chainView->setVisible(!on);
        panel->setVisible(!on);
    };
    addAndMakeVisible(tunerButton);

    addButton.onClick = [this] { showAddMenu(); };
    removeButton.onClick = [this] {
        processor.removeBlock(selection.slotId);
        select({});
    };
    leftButton.onClick = [this] { moveSelected(-1); };
    rightButton.onClick = [this] { moveSelected(+1); };
    splitButton.onClick = [this] {
        const auto pos = insertPosition();
        processor.addSplit(pos.path < 0 ? pos.node : pos.node + 1);
        rebuild();
    };
    unsplitButton.onClick = [this] {
        processor.removeSplit(selection.node);
        select({});
    };
    for (auto* b : {&addButton, &removeButton, &leftButton, &rightButton, &splitButton, &unsplitButton})
        addAndMakeVisible(b);

    loadPresetButton.onClick = [this] { loadPresetFile(); };
    savePresetButton.onClick = [this] { savePresetFile(); };
    loadPresetButton.setTooltip("Load a preset file from anywhere");
    savePresetButton.setTooltip("Write the current sound to a preset file anywhere");
    previousPreset.onClick = [this] { processor.stepPreset(-1); select({}); };
    nextPreset.onClick = [this] { processor.stepPreset(+1); select({}); };
    savePreset.onClick = [this] { saveToLibrary(); };
    deletePreset.onClick = [this] { deleteFromLibrary(); };
    favouriteToggle.onClick = [this] {
        if (const auto index = processor.getCurrentPresetIndex())
        {
            processor.getPresetLibrary().setFavourite(*index, favouriteToggle.getToggleState());
            refreshPresetMenu();
        }
    };
    presetMenu.setTextWhenNothingSelected("No preset");
    presetMenu.onChange = [this] {
        const int id = presetMenu.getSelectedId();
        if (id <= 0 || processor.getCurrentPresetIndex() == static_cast<size_t>(id - 1))
            return;
        const auto error = processor.loadLibraryPreset(static_cast<size_t>(id - 1));
        if (error.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Preset not loaded", error);
        select({});
    };
    for (juce::Component* c : {static_cast<juce::Component*>(&previousPreset), static_cast<juce::Component*>(&presetMenu),
                               static_cast<juce::Component*>(&nextPreset), static_cast<juce::Component*>(&savePreset),
                               static_cast<juce::Component*>(&deletePreset), static_cast<juce::Component*>(&favouriteToggle)})
        addAndMakeVisible(c);
    blindToggle.setToggleState(processor.isBlindMode(), juce::dontSendNotification);
    blindToggle.setTooltip("Listening tests: show blocks by category only, not by model");
    blindToggle.onClick = [this] {
        processor.setBlindMode(blindToggle.getToggleState());
        rebuild();
    };
    for (juce::Component* c : {static_cast<juce::Component*>(&loadPresetButton),
                               static_cast<juce::Component*>(&savePresetButton), static_cast<juce::Component*>(&blindToggle)})
        addAndMakeVisible(c);

    auto setUpGain = [this](juce::Slider& s, juce::Label& l, juce::RangedAudioParameter& param,
                            std::unique_ptr<juce::SliderParameterAttachment>& attachment) {
        s.setSliderStyle(juce::Slider::LinearHorizontal);
        s.setTextBoxStyle(juce::Slider::TextBoxRight, false, 70, 20);
        attachment = std::make_unique<juce::SliderParameterAttachment>(param, s);
        l.setColour(juce::Label::textColourId, dimText);
        addAndMakeVisible(s);
        addAndMakeVisible(l);
    };
    setUpGain(inputSlider, inputLabel, *processor.getInputGainParameter(), inputAttachment);
    setUpGain(outputSlider, outputLabel, *processor.getOutputGainParameter(), outputAttachment);

    setResizable(true, true);
    setResizeLimits(880, 460, 2400, 1200);
    setSize(960, 520);
    rebuild();
    startTimerHz(15);
}

SuperModelerEditor::~SuperModelerEditor()
{
    tunerView->setVisible(false); // stops the analysis and unmutes
    setLookAndFeel(nullptr);
}

void SuperModelerEditor::paint(juce::Graphics& g)
{
    g.fillAll(background);
    g.setColour(textColour);
    g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
    g.drawText("SuperModeler", 12, 8, 200, 28, juce::Justification::centredLeft);
}

void SuperModelerEditor::resized()
{
    auto area = getLocalBounds().reduced(10);
    auto top = area.removeFromTop(32);
    top.removeFromLeft(170);
    for (auto* b : {&addButton, &removeButton, &leftButton, &rightButton, &splitButton, &unsplitButton})
    {
        const int w = b == &leftButton || b == &rightButton ? 34 : 100;
        b->setBounds(top.removeFromLeft(w).reduced(2));
    }

    area.removeFromTop(4);
    auto presets = area.removeFromTop(30);
    previousPreset.setBounds(presets.removeFromLeft(34).reduced(2));
    presetMenu.setBounds(presets.removeFromLeft(300).reduced(2));
    nextPreset.setBounds(presets.removeFromLeft(34).reduced(2));
    presets.removeFromLeft(8);
    favouriteToggle.setBounds(presets.removeFromLeft(96).reduced(2));
    savePreset.setBounds(presets.removeFromLeft(80).reduced(2));
    deletePreset.setBounds(presets.removeFromLeft(70).reduced(2));
    blindToggle.setBounds(presets.removeFromRight(70).reduced(2));
    tunerButton.setBounds(presets.removeFromRight(80).reduced(2));
    savePresetButton.setBounds(presets.removeFromRight(90).reduced(2));
    loadPresetButton.setBounds(presets.removeFromRight(90).reduced(2));

    auto bottom = area.removeFromBottom(30);
    inputLabel.setBounds(bottom.removeFromLeft(50));
    inputSlider.setBounds(bottom.removeFromLeft(220));
    bottom.removeFromLeft(16);
    outputLabel.setBounds(bottom.removeFromLeft(56));
    outputSlider.setBounds(bottom.removeFromLeft(220));

    area.removeFromTop(6);
    tunerView->setBounds(area);
    chainView->setBounds(area.removeFromTop(area.getHeight() / 2));
    area.removeFromTop(8);
    panel->setBounds(area);
}

void SuperModelerEditor::timerCallback()
{
    if (shownPresetVersion != processor.getPresetVersion())
        refreshPresetMenu();
    if (shownLayoutVersion != processor.getLayoutVersion())
        rebuild();
    panel->refresh();
    chainView->setLayout(processor.getLayout(), selection); // on/off may follow automation
}

void SuperModelerEditor::rebuild()
{
    chainView->blind = processor.isBlindMode();
    shownLayoutVersion = processor.getLayoutVersion();
    if (selection.slotId != 0 && sm::chain::findBlock(processor.getLayout(), selection.slotId) == nullptr)
        selection = {};
    if (selection.slotId != 0)
        if (const auto pos = sm::chain::positionOf(processor.getLayout(), selection.slotId))
        {
            selection.node = pos->node;
            selection.path = pos->path;
        }
    chainView->setLayout(processor.getLayout(), selection);
    panel->show(selection.slotId);
    updateButtons();
}

void SuperModelerEditor::select(const Selection& s)
{
    selection = s;
    rebuild();
}

void SuperModelerEditor::updateButtons()
{
    const auto& layout = processor.getLayout();
    const auto* ref = sm::chain::findBlock(layout, selection.slotId);
    const bool isMixer = ref != nullptr && ref->typeId == sm::blocks::mixerTypeId;
    const bool inSplit = selection.node < layout.nodes.size() && layout.nodes[selection.node].kind == sm::ChainNode::Kind::Split
                         && (selection.slotId != 0 || selection.emptyPath);
    removeButton.setEnabled(ref != nullptr && !isMixer);
    leftButton.setEnabled(ref != nullptr && !isMixer);
    rightButton.setEnabled(ref != nullptr && !isMixer);
    unsplitButton.setEnabled(inSplit);
}

sm::ChainPosition SuperModelerEditor::insertPosition() const
{
    const auto& layout = processor.getLayout();
    if (selection.emptyPath)
        return {selection.node, selection.path, 0};
    const auto* ref = sm::chain::findBlock(layout, selection.slotId);
    if (ref == nullptr)
        return {layout.nodes.size(), -1, 0};
    if (ref->typeId == sm::blocks::mixerTypeId)
        return {selection.node + 1, -1, 0}; // after the split
    const auto pos = sm::chain::positionOf(layout, selection.slotId);
    if (pos->path < 0)
        return {pos->node + 1, -1, 0};
    return {pos->node, pos->path, pos->index + 1};
}

void SuperModelerEditor::showAddMenu()
{
    juce::PopupMenu menu;
    std::map<sm::BlockCategory, juce::PopupMenu> byCategory;
    const auto& types = sm::blocks::blockTypes();
    for (size_t i = 0; i < types.size(); ++i)
        byCategory[types[i].category].addItem(static_cast<int>(i) + 1, types[i].name);
    for (auto& [category, sub] : byCategory)
        menu.addSubMenu(sm::toString(category), sub);

    juce::Component::SafePointer<SuperModelerEditor> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(addButton), [safe](int result) {
        if (safe == nullptr || result <= 0)
            return;
        const auto& info = sm::blocks::blockTypes()[static_cast<size_t>(result - 1)];
        const auto slot = safe->processor.addBlock(info.typeId, safe->insertPosition());
        if (slot != 0)
            safe->select({slot, 0, -1, false});
    });
}

void SuperModelerEditor::moveSelected(int direction)
{
    const auto pos = sm::chain::positionOf(processor.getLayout(), selection.slotId);
    if (!pos)
        return;
    // Positions are given as before the move: "after the next one" is two steps on.
    sm::ChainPosition to = *pos;
    if (pos->path < 0)
    {
        if (direction < 0 && pos->node == 0)
            return;
        to.node = direction < 0 ? pos->node - 1 : pos->node + 2;
    }
    else
    {
        if (direction < 0 && pos->index == 0)
            return;
        to.index = direction < 0 ? pos->index - 1 : pos->index + 2;
    }
    processor.moveBlock(selection.slotId, to);
    rebuild();
}

void SuperModelerEditor::loadPresetFile()
{
    presetChooser = std::make_unique<juce::FileChooser>("Load a SuperModeler preset", juce::File{}, "*.smpreset;*.json");
    juce::Component::SafePointer<SuperModelerEditor> safe(this);
    presetChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                               [safe](const juce::FileChooser& fc) {
                                   if (safe == nullptr || fc.getResult() == juce::File{})
                                       return;
                                   std::string error;
                                   const auto text = fc.getResult().loadFileAsString().toStdString();
                                   if (auto preset = sm::fromJson(text, error))
                                   {
                                       safe->processor.applyPreset(*preset);
                                       safe->select({});
                                   }
                                   else
                                       juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                                                              "Preset not loaded", error);
                               });
}

void SuperModelerEditor::savePresetFile()
{
    presetChooser = std::make_unique<juce::FileChooser>("Save the preset", juce::File{}, "*.smpreset");
    juce::Component::SafePointer<SuperModelerEditor> safe(this);
    presetChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                   | juce::FileBrowserComponent::warnAboutOverwriting,
                               [safe](const juce::FileChooser& fc) {
                                   auto file = fc.getResult();
                                   if (safe == nullptr || file == juce::File{})
                                       return;
                                   if (!file.hasFileExtension("smpreset"))
                                       file = file.withFileExtension("smpreset");
                                   auto preset = safe->processor.makePreset();
                                   preset.name = file.getFileNameWithoutExtension().toStdString();
                                   if (!file.replaceWithText(sm::toJson(preset)))
                                       juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                                                              "Preset not saved",
                                                                              "Could not write " + file.getFullPathName());
                               });
}

// ---- Preset library ----------------------------------------------------------------------------

namespace
{
/** A two-button question: `action` answers 1, Cancel 0. */
juce::MessageBoxOptions confirm(juce::MessageBoxIconType icon, const juce::String& title, const juce::String& message,
                                const juce::String& action, juce::Component* parent)
{
    return juce::MessageBoxOptions{}
        .withIconType(icon)
        .withTitle(title)
        .withMessage(message)
        .withButton(action, 1)
        .withButton("Cancel", 0)
        .withAssociatedComponent(parent);
}
} // namespace

void SuperModelerEditor::refreshPresetMenu()
{
    shownPresetVersion = processor.getPresetVersion();
    auto& library = processor.getPresetLibrary();
    const auto& entries = library.entries();
    presetMenu.clear(juce::dontSendNotification);

    // Favourites first, then factory and user presets under a heading per category.
    std::vector<size_t> favourites;
    for (size_t i = 0; i < entries.size(); ++i)
        if (library.isFavourite(i))
            favourites.push_back(i);
    auto add = [&](size_t i, const juce::String& prefix) {
        // Item id = library index + 1; a favourite is listed only under Favourites, so ids stay unique.
        presetMenu.addItem(prefix + juce::String(entries[i].name), static_cast<int>(i) + 1);
    };
    if (!favourites.empty())
    {
        presetMenu.addSectionHeading("Favourites");
        for (const auto i : favourites)
            add(i, juce::String(juce::CharPointer_UTF8("\xe2\x98\x85 ")));
    }
    juce::String heading = "\x01";
    for (size_t i = 0; i < entries.size(); ++i)
    {
        if (library.isFavourite(i))
            continue;
        const auto& e = entries[i];
        const juce::String h = e.factory ? "Factory: " + juce::String(e.category)
                                         : (e.category.empty() ? juce::String("User") : "User: " + juce::String(e.category));
        if (h != heading)
            presetMenu.addSectionHeading(heading = h);
        add(i, {});
    }

    const auto current = processor.getCurrentPresetIndex();
    if (current)
        presetMenu.setSelectedId(static_cast<int>(*current) + 1, juce::dontSendNotification);
    else
        presetMenu.setText(processor.getPresetName().isEmpty() ? "Untitled" : processor.getPresetName(),
                           juce::dontSendNotification);
    const bool isUser = current && !entries[*current].factory;
    deletePreset.setEnabled(isUser);
    favouriteToggle.setEnabled(current.has_value());
    favouriteToggle.setToggleState(current && library.isFavourite(*current), juce::dontSendNotification);
}

void SuperModelerEditor::saveToLibrary()
{
    const auto current = processor.getCurrentPresetIndex();
    const auto& entries = processor.getPresetLibrary().entries();
    const bool fromUser = current && !entries[*current].factory;

    dialog = std::make_unique<juce::AlertWindow>("Save preset",
                                                 "Saved in " + juce::String(processor.getPresetLibrary().getUserFolder().string()),
                                                 juce::MessageBoxIconType::NoIcon, this);
    dialog->addTextEditor("name", processor.getPresetName(), "Name");
    dialog->addTextEditor("category", fromUser ? juce::String(entries[*current].category) : juce::String(), "Folder (optional)");
    dialog->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    dialog->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<SuperModelerEditor> safe(this);
    dialog->enterModalState(true, juce::ModalCallbackFunction::create([safe](int result) {
        if (safe == nullptr || safe->dialog == nullptr)
            return;
        const auto name = safe->dialog->getTextEditorContents("name").trim();
        const auto category = safe->dialog->getTextEditorContents("category").trim();
        safe->dialog.reset();
        if (result != 1)
            return;
        if (name.isEmpty())
        {
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Preset not saved",
                                                   "Give the preset a name.");
            return;
        }
        auto& library = safe->processor.getPresetLibrary();
        auto folder = juce::File(library.getUserFolder().string());
        if (category.isNotEmpty())
            folder = folder.getChildFile(sm::PresetLibrary::safeFileName(category.toStdString()));
        const auto file = folder.getChildFile(sm::PresetLibrary::safeFileName(name.toStdString()) + ".smpreset");
        auto save = [safe, name, category] {
            if (safe == nullptr)
                return;
            const auto error = safe->processor.saveUserPreset(name, category);
            if (error.isNotEmpty())
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Preset not saved", error);
            safe->refreshPresetMenu();
        };
        if (!file.existsAsFile())
            return save();
        juce::AlertWindow::showAsync(confirm(juce::MessageBoxIconType::QuestionIcon, "Replace preset?",
                                             "A preset called \"" + name + "\" already exists. Replace it?", "Replace", safe),
                                     [save](int ok) {
                                         if (ok == 1)
                                             save();
                                     });
    }));
}

void SuperModelerEditor::deleteFromLibrary()
{
    const auto current = processor.getCurrentPresetIndex();
    if (!current || processor.getPresetLibrary().entries()[*current].factory)
        return;
    const auto key = processor.getPresetLibrary().entries()[*current].key;
    juce::Component::SafePointer<SuperModelerEditor> safe(this);
    juce::AlertWindow::showAsync(
        confirm(juce::MessageBoxIconType::WarningIcon, "Delete preset?",
                "Delete \"" + processor.getPresetName() + "\"? The file goes for good.", "Delete", this),
        [safe, key](int ok) {
            if (safe == nullptr || ok != 1)
                return;
            auto& library = safe->processor.getPresetLibrary();
            const auto index = library.find(key);
            std::string error;
            if (index && !library.remove(*index, error))
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Preset not deleted", error);
            safe->processor.rescanPresets(); // the sound stays; it is just no longer in the library
        });
}
