// SPDX-License-Identifier: GPL-3.0-only
#include "PluginEditor.h"

#include "Look.h"
#include "sm/blocks/AmpModels.h"

#include <map>

namespace
{
const juce::Colour background = look::background, panelColour = look::card, textColour = look::text,
                   dimText = look::dim, accent = look::accent;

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
    std::function<void(juce::Rectangle<int>)> onAdd;                 // the + button, in screen coordinates
    std::function<void(const Selection&, juce::Point<int>)> onMenu; // right click on a tile
    std::function<void()> onDelete;                                 // Delete or Backspace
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
        g.fillAll(look::strip);
        const int midY = getHeight() / 2;
        // The signal line from IN to OUT, behind the tiles.
        g.setColour(juce::Colour(0xff3a3f48));
        g.fillRect(inOutWidth - 6, midY - 1, addBounds.getX() - inOutWidth + 6, 2);
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.setColour(look::dim);
        g.drawText("IN", 0, midY - 10, inOutWidth - 10, 20, juce::Justification::centredRight);
        g.drawText("OUT", getWidth() - inOutWidth, midY - 10, inOutWidth - 6, 20, juce::Justification::centredLeft);

        for (size_t b = 0; b < splitBoxes.size(); ++b)
        {
            const auto box = splitBoxes[b].toFloat();
            g.setColour(look::strip);
            g.fillRoundedRectangle(box, 12.0f);
            const float dashes[] = {4.0f, 3.0f};
            juce::Path outline;
            outline.addRoundedRectangle(box.reduced(0.5f), 12.0f);
            juce::PathStrokeType(1.0f).createDashedStroke(outline, outline, dashes, 2);
            g.setColour(juce::Colour(0xff3a3f48));
            g.fillPath(outline);
            g.setColour(look::dim);
            g.setFont(juce::FontOptions(10.0f));
            g.drawText("A", juce::Rectangle<float>(box.getX() + 6.0f, box.getCentreY() - 34.0f, 12.0f, 20.0f),
                       juce::Justification::centred);
            g.drawText("B", juce::Rectangle<float>(box.getX() + 6.0f, box.getCentreY() + 14.0f, 12.0f, 20.0f),
                       juce::Justification::centred);
        }

        // + adds a block at the end.
        const auto plus = addBounds.toFloat().reduced(0.5f);
        g.setColour(look::strip);
        g.fillEllipse(plus);
        const float dashes[] = {3.0f, 3.0f};
        juce::Path ring;
        ring.addEllipse(plus);
        juce::PathStrokeType(1.0f).createDashedStroke(ring, ring, dashes, 2);
        g.setColour(addHover ? look::accent : juce::Colour(0xff5a606a));
        g.fillPath(ring);
        g.setFont(juce::FontOptions(20.0f));
        g.drawText("+", addBounds, juce::Justification::centred);
        if (tiles.empty())
        {
            g.setColour(look::dim);
            g.setFont(juce::FontOptions(13.0f));
            g.drawText("Empty chain: add a block with +", getLocalBounds().withTrimmedLeft(addBounds.getRight() + 16),
                       juce::Justification::centredLeft);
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

    void mouseMove(const juce::MouseEvent& e) override
    {
        const bool over = addBounds.contains(e.getPosition());
        if (over != addHover)
        {
            addHover = over;
            repaint(addBounds);
        }
    }

    void mouseExit(const juce::MouseEvent&) override
    {
        addHover = false;
        repaint(addBounds);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        pressedSlot = 0;
        if (addBounds.contains(e.getPosition()))
        {
            onAdd(localAreaToGlobal(addBounds));
            return;
        }
        for (const auto& t : tiles)
            if (t.bounds.contains(e.getPosition()))
            {
                if (e.mods.isPopupMenu())
                {
                    onSelect(t.selection);
                    onMenu(t.selection, e.getScreenPosition());
                    return;
                }
                if (t.slotId != 0 && !t.mixer && ledBounds(t).expanded(6).contains(e.getPosition()))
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
        if (!dragging && (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey))
        {
            onDelete();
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
        juce::String name, category, summary;
        juce::Colour colour;
        bool enabled = true;
        bool mixer = false;
        bool selected = false;
        bool compact = false; // inside a split path
        Selection selection;
    };

    static constexpr int inOutWidth = 40;

    /** The on/off light, top right; also its click area (a little larger). */
    static juce::Rectangle<int> ledBounds(const Tile& t)
    {
        const auto r = t.shown.toNearestInt();
        return t.compact ? juce::Rectangle<int>{r.getRight() - 16, r.getCentreY() - 4, 8, 8}
                         : juce::Rectangle<int>{r.getRight() - 18, r.getY() + 14, 8, 8};
    }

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
        const auto r = t.shown;
        if (t.slotId == 0) // empty split path
        {
            g.setColour(look::dim.withAlpha(t.selected ? 0.9f : 0.4f));
            const float dashes[] = {4.0f, 4.0f};
            juce::Path outline;
            outline.addRoundedRectangle(r.reduced(1.0f), 8.0f);
            juce::PathStrokeType(1.0f).createDashedStroke(outline, outline, dashes, 2);
            g.fillPath(outline);
            g.setFont(juce::FontOptions(11.0f));
            g.drawText(t.name, r.toNearestInt(), juce::Justification::centred);
            return;
        }

        const float corner = t.selected ? 12.0f : 10.0f;
        g.setColour(t.selected ? t.colour.darker(2.2f).withSaturation(0.35f) : juce::Colour(0xff1d2026));
        g.fillRoundedRectangle(r, corner);
        g.saveState();
        juce::Path clip;
        clip.addRoundedRectangle(r, corner);
        g.reduceClipRegion(clip);
        g.setColour(t.colour.withAlpha(t.enabled ? 1.0f : 0.4f));
        g.fillRect(r.withHeight(t.selected ? 5.0f : 4.0f));
        g.restoreState();
        g.setColour(t.selected ? look::accent : look::border);
        g.drawRoundedRectangle(r.reduced(t.selected ? 1.0f : 0.5f), corner, t.selected ? 2.0f : 1.0f);

        const float alpha = t.enabled ? 1.0f : 0.5f;
        auto inner = r.reduced(t.compact ? 8.0f : 10.0f).withTrimmedTop(t.compact ? 0.0f : 4.0f);
        if (!t.compact)
        {
            auto row = inner.removeFromTop(14.0f);
            g.setFont(juce::FontOptions(10.0f));
            g.setColour(look::dim.withAlpha(alpha));
            g.drawText(t.category.toUpperCase(), row, juce::Justification::centredLeft);
            inner.removeFromTop(4.0f);
        }
        if (!t.mixer)
        {
            g.setColour(t.enabled ? (t.selected ? look::accent : look::good) : juce::Colour(0xff4a4f57));
            g.fillEllipse(ledBounds(t).toFloat());
        }
        g.setColour(look::text.withAlpha(alpha));
        g.setFont(juce::FontOptions(t.selected ? 16.0f : 13.0f, juce::Font::bold));
        if (t.compact)
            g.drawFittedText(t.name, inner.toNearestInt().withTrimmedRight(12), juce::Justification::centredLeft, 1);
        else
            g.drawFittedText(t.name, inner.removeFromTop(t.selected ? 22.0f : 34.0f).toNearestInt(),
                             juce::Justification::topLeft, 2);
        if (t.selected && t.summary.isNotEmpty())
        {
            g.setFont(juce::FontOptions(11.0f));
            g.setColour(look::text.withAlpha(0.7f * alpha));
            g.drawFittedText(t.summary, inner.toNearestInt(), juce::Justification::topLeft, 2);
        }
    }

    Tile blockTile(const sm::ChainBlockRef& ref, size_t node, int path) const
    {
        const auto info = infoFor(ref.typeId);
        Tile t;
        t.slotId = ref.slotId;
        t.name = displayName(info, blind);
        t.category = sm::toString(info.category);
        t.colour = categoryColour(info.category);
        t.enabled = ref.store->enabled.load();
        t.mixer = ref.typeId == sm::blocks::mixerTypeId;
        if (t.mixer)
        {
            t.name = "Mix";
            t.category = "A / B";
        }
        t.selection = {ref.slotId, node, path, false};
        t.selected = ref.slotId == selection.slotId;
        // The selected block shows its first settings, e.g. "Gain 6.5 · Master 5.0".
        juce::StringArray parts;
        for (size_t i = 0; i < info.parameters.size() && parts.size() < 2; ++i)
            if (info.parameters[i].curve != sm::ParameterCurve::Toggle)
                parts.add(juce::String(info.parameters[i].name) + " "
                          + juce::String(info.parameters[i].toText(ref.store->get(i))));
        t.summary = parts.joinIntoString(juce::String(juce::CharPointer_UTF8(" \xc2\xb7 ")));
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
        constexpr int tileW = 100, tileH = 86, bigW = 150, bigH = 104, gap = 18, pathW = 92, pathH = 40;
        const int midY = getHeight() / 2;
        int x = inOutWidth;

        for (size_t n = 0; n < chain.nodes.size(); ++n)
        {
            const auto& node = chain.nodes[n];
            if (node.kind == sm::ChainNode::Kind::Block)
            {
                auto t = blockTile(node.block, n, -1);
                const int w = t.selected ? bigW : tileW, h = t.selected ? bigH : tileH;
                t.bounds = {x, midY - h / 2, w, h};
                tiles.push_back(t);
                nodeCentres.push_back(t.bounds.getCentreX());
                x += w + gap;
                continue;
            }

            // A split: paths A and B as two rows of small tiles, then the mixer.
            const int boxX = x;
            x += 8;
            const size_t longest = std::max<size_t>({node.pathA.size(), node.pathB.size(), 1});
            for (int p = 0; p < 2; ++p)
            {
                const auto& path = p == 0 ? node.pathA : node.pathB;
                const int y = p == 0 ? midY - pathH - 4 : midY + 4;
                int px = x + 16; // room for the path letter
                if (path.empty())
                {
                    Tile t;
                    t.name = "empty";
                    t.compact = true;
                    t.selection = {0, n, p, true};
                    t.selected = selection.emptyPath && selection.node == n && selection.path == p;
                    t.bounds = {px, y, pathW, pathH};
                    tiles.push_back(t);
                }
                for (const auto& ref : path)
                {
                    auto t = blockTile(ref, n, p);
                    t.compact = true;
                    t.bounds = {px, y, pathW, pathH};
                    tiles.push_back(t);
                    px += pathW + 6;
                }
            }
            x += 16 + static_cast<int>(longest) * (pathW + 6) + 4;
            auto mixer = blockTile(node.mixer, n, -1);
            mixer.compact = true;
            mixer.bounds = {x, midY - pathH / 2, 48, pathH};
            tiles.push_back(mixer);
            x += 48 + 8;
            splitBoxes.push_back({boxX, midY - pathH - 12, x - boxX, 2 * pathH + 24});
            splitNodes.push_back(n);
            nodeCentres.push_back(splitBoxes.back().getCentreX());
            x += gap;
        }
        addBounds = {x, midY - 20, 40, 40};
        x += 40 + gap + inOutWidth;

        // Tiles glide from where they were drawn to their new place.
        bool animate = false;
        for (auto& t : tiles)
        {
            const auto it = t.slotId != 0 ? previous.find(t.slotId) : previous.end();
            t.shown = it != previous.end() ? it->second : t.bounds.toFloat();
            if (it != previous.end() && it->second.toNearestInt().getWidth() != t.bounds.getWidth())
                t.shown = t.bounds.toFloat().withPosition(it->second.getPosition()); // size changes at once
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
    juce::Rectangle<int> addBounds;
    bool addHover = false;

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
        title.setFont(juce::FontOptions(22.0f, juce::Font::bold));
        addChildComponent(loadIr);
        addChildComponent(builtIn);

        // The amp model selector: swaps the amp in place, keeping its spot in the chain.
        for (size_t i = 0; i < sm::blocks::ampModels().size(); ++i)
            model.addItem(sm::blocks::ampModels()[i].info.name, static_cast<int>(i) + 1);
        model.setTooltip("Amp model");
        model.onChange = [this] {
            const int i = model.getSelectedItemIndex();
            if (i >= 0 && i < static_cast<int>(sm::blocks::ampModels().size()))
                processor.replaceBlock(slotId, sm::blocks::ampModels()[static_cast<size_t>(i)].info.typeId);
            // The editor's timer sees the new layout and shows the new model's knobs.
        };
        addChildComponent(model);
    }

    void show(uint32_t newSlot)
    {
        slotId = newSlot;
        controls.clear();
        const auto* ref = sm::chain::findBlock(processor.getLayout(), slotId);
        isCab = ref != nullptr && ref->typeId == "cab.ir";
        // In blind mode the model stays hidden, so no selector either.
        isAmp = ref != nullptr && sm::blocks::findAmpModel(ref->typeId) != nullptr && !processor.isBlindMode();
        title.setVisible(ref != nullptr);
        model.setVisible(isAmp);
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
        title.setText(isAmp ? juce::String("Amp") : displayName(info, processor.isBlindMode()), juce::dontSendNotification);
        if (isAmp)
            for (size_t i = 0; i < sm::blocks::ampModels().size(); ++i)
                if (sm::blocks::ampModels()[i].info.typeId == ref->typeId)
                    model.setSelectedItemIndex(static_cast<int>(i), juce::dontSendNotification);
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
            if (c->slider)
                c->value.setText(c->slider->getTextFromValue(c->slider->getValue()), juce::dontSendNotification);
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
        // A card; amps get the warm cabinet colours of the mockup.
        const bool amp = store && info.category == sm::BlockCategory::Amp;
        const auto r = getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(amp ? look::ampCard : look::card);
        g.fillRoundedRectangle(r, 14.0f);
        if (store)
        {
            auto face = r.withTrimmedTop(static_cast<float>(headerHeight));
            g.saveState();
            juce::Path clip;
            clip.addRoundedRectangle(r, 14.0f);
            g.reduceClipRegion(clip);
            g.setColour(amp ? look::ampFace : look::card.brighter(0.03f));
            g.fillRect(face);
            g.setColour(amp ? look::ampBorder : look::border);
            g.fillRect(face.withHeight(1.0f));
            g.restoreState();
        }
        g.setColour(amp ? look::ampBorder : look::border);
        g.drawRoundedRectangle(r, 14.0f, 1.0f);
        if (!store)
        {
            g.setColour(dimText);
            g.drawText("Select a block in the chain to edit it", getLocalBounds(), juce::Justification::centred);
        }
    }

    void resized() override
    {
        auto area = getLocalBounds();
        auto top = area.removeFromTop(headerHeight).reduced(20, 12);
        if (isAmp)
        {
            title.setBounds(top.removeFromLeft(70));
            model.setBounds(top.removeFromLeft(240).withSizeKeepingCentre(240, 32));
        }
        else
            title.setBounds(top.removeFromLeft(260));
        if (isCab)
        {
            builtIn.setBounds(top.removeFromRight(80));
            top.removeFromRight(6);
            loadIr.setBounds(top.removeFromRight(100));
            top.removeFromRight(10);
            irName.setBounds(top);
        }
        area = area.reduced(16, 10);

        // Controls spread evenly over the face, knobs as large as fit (up to 96 px).
        if (controls.empty())
            return;
        const int count = static_cast<int>(controls.size());
        const int cellW = std::min(124, area.getWidth() / count);
        const int knob = std::clamp(std::min(cellW - 12, area.getHeight() - 52), 40, 96);
        const int spare = area.getWidth() - cellW * count;
        int x = area.getX() + spare / 2;
        for (auto& c : controls)
        {
            auto cell = juce::Rectangle<int>{x, area.getY(), cellW, area.getHeight()}.withSizeKeepingCentre(cellW, knob + 44);
            auto face = cell.removeFromTop(knob);
            c->label.setBounds(cell.removeFromTop(22));
            c->value.setBounds(cell.removeFromTop(20));
            if (c->slider)
                c->slider->setBounds(face.withSizeKeepingCentre(knob, knob));
            if (c->combo)
                c->combo->setBounds(face.withSizeKeepingCentre(cellW - 12, 30));
            if (c->toggle)
                c->toggle->setBounds(face.withSizeKeepingCentre(cellW - 12, 30));
            x += cellW;
        }
    }

private:
    struct Control
    {
        int index = 0;
        juce::Label label, value;
        std::unique_ptr<juce::Slider> slider;
        std::unique_ptr<juce::ComboBox> combo;
        std::unique_ptr<juce::ToggleButton> toggle;
    };

    std::unique_ptr<Control> makeControl(int index)
    {
        auto c = std::make_unique<Control>();
        c->index = index;
        const auto spec = info.parameters[static_cast<size_t>(index)];
        c->label.setText(juce::String(spec.name).toUpperCase(), juce::dontSendNotification);
        c->label.setJustificationType(juce::Justification::centred);
        c->label.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        c->label.setColour(juce::Label::textColourId, textColour.withAlpha(0.85f));
        addAndMakeVisible(c->label);
        c->value.setJustificationType(juce::Justification::centred);
        c->value.setFont(juce::FontOptions(12.0f));
        c->value.setColour(juce::Label::textColourId, dimText);
        if (spec.curve == sm::ParameterCurve::Linear || spec.curve == sm::ParameterCurve::Logarithmic)
            addAndMakeVisible(c->value);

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
            auto s = std::make_unique<juce::Slider>(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox);
            s->setRange(spec.minValue, spec.maxValue);
            s->setDoubleClickReturnValue(true, spec.defaultValue);
            s->setColour(juce::Slider::rotarySliderFillColourId, accent);
            s->setColour(juce::Slider::rotarySliderOutlineColourId,
                         info.category == sm::BlockCategory::Amp ? look::ampBorder : look::border);
            s->setPopupDisplayEnabled(true, true, nullptr);
            // Knob travel follows the parameter's own curve.
            s->setNormalisableRange({spec.minValue, spec.maxValue,
                                     [spec](double, double, double n) { return static_cast<double>(spec.fromNormalised(static_cast<float>(n))); },
                                     [spec](double, double, double v) { return static_cast<double>(spec.toNormalised(static_cast<float>(v))); }});
            s->textFromValueFunction = [spec](double v) { return juce::String(spec.toText(static_cast<float>(v))); };
            s->valueFromTextFunction = [](const juce::String& t) { return t.getDoubleValue(); };
            s->onDragStart = begin;
            s->onDragEnd = end;
            s->onValueChange = [this, slot, index, slider = s.get(), value = &c->value] {
                processor.setBlockParameter(slot, index, static_cast<float>(slider->getValue()));
                value->setText(slider->getTextFromValue(slider->getValue()), juce::dontSendNotification);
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

    static constexpr int headerHeight = 58;
    SuperModelerProcessor& processor;
    uint32_t slotId = 0;
    sm::BlockInfo info;
    std::shared_ptr<sm::ParameterStore> store;
    std::vector<std::unique_ptr<Control>> controls;
    bool isCab = false, isAmp = false;
    juce::Label title, irName;
    juce::ComboBox model;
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

// ---- Side panel ------------------------------------------------------------------------------

/** Cards beside the block controls: the chain's cab IR, host automation of the block, in and out. */
class SuperModelerEditor::SidePanel final : public juce::Component
{
public:
    explicit SidePanel(SuperModelerProcessor& p) : processor(p)
    {
        loadIr.onClick = [this] { chooseImpulse(); };
        builtIn.onClick = [this] {
            processor.useBuiltInImpulse(cabSlot);
            refresh();
        };
        for (auto* l : {&cabName, &automation})
        {
            l->setColour(juce::Label::textColourId, look::text);
            l->setJustificationType(juce::Justification::topLeft);
            addAndMakeVisible(l);
        }
        cabName.setFont(juce::FontOptions(14.0f, juce::Font::bold));
        cabName.setBorderSize({});
        automation.setFont(juce::FontOptions(13.0f));
        automation.setBorderSize({});
        automation.setColour(juce::Label::textColourId, look::text.withAlpha(0.8f));
        addAndMakeVisible(loadIr);
        addAndMakeVisible(builtIn);

        auto setUpGain = [this](juce::Slider& s, juce::RangedAudioParameter& param,
                                std::unique_ptr<juce::SliderParameterAttachment>& attachment) {
            s.setSliderStyle(juce::Slider::LinearBar);
            s.setColour(juce::Slider::trackColourId, look::accent.withAlpha(0.55f));
            s.setColour(juce::Slider::backgroundColourId, look::border);
            s.setColour(juce::Slider::textBoxTextColourId, look::text);
            s.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            s.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
            s.setTextValueSuffix(" dB");
            attachment = std::make_unique<juce::SliderParameterAttachment>(param, s);
            addAndMakeVisible(s);
        };
        setUpGain(input, *processor.getInputGainParameter(), inputAttachment);
        setUpGain(output, *processor.getOutputGainParameter(), outputAttachment);
    }

    void setBlock(uint32_t slot)
    {
        blockSlot = slot;
        refresh();
    }

    void refresh()
    {
        // The first cab in the chain.
        cabSlot = 0;
        for (const auto* ref : sm::chain::allBlocks(processor.getLayout()))
            if (ref->typeId == "cab.ir")
            {
                cabSlot = ref->slotId;
                break;
            }
        cabName.setText(cabSlot != 0 ? processor.getImpulseName(cabSlot) : juce::String("No cab in the chain"),
                        juce::dontSendNotification);
        loadIr.setEnabled(cabSlot != 0);
        builtIn.setEnabled(cabSlot != 0);

        juce::StringArray lines;
        if (const auto* ref = sm::chain::findBlock(processor.getLayout(), blockSlot))
        {
            const auto info = infoFor(ref->typeId);
            for (int i = 0; i < static_cast<int>(info.parameters.size()); ++i)
                if (const auto* c = processor.controlFor(blockSlot, i))
                    lines.add(juce::String(info.parameters[static_cast<size_t>(i)].name) + juce::String(juce::CharPointer_UTF8(" \xe2\x86\x92 ")) + c->paramID);
            if (const auto* c = processor.controlFor(blockSlot, -1))
                lines.add(juce::String("On/off") + juce::String(juce::CharPointer_UTF8(" \xe2\x86\x92 ")) + c->paramID);
        }
        automation.setText(lines.isEmpty() ? juce::String("Select a block") : lines.joinIntoString("\n"),
                           juce::dontSendNotification);
    }

    void paint(juce::Graphics& g) override
    {
        for (const auto& [area, title] : {std::pair{cabCard, "CAB"}, std::pair{automationCard, "HOST AUTOMATION"},
                                          std::pair{gainCard, "INPUT AND OUTPUT"}})
        {
            g.setColour(look::card);
            g.fillRoundedRectangle(area.toFloat(), 12.0f);
            g.setColour(look::border);
            g.drawRoundedRectangle(area.toFloat().reduced(0.5f), 12.0f, 1.0f);
            g.setColour(look::dim);
            g.setFont(juce::FontOptions(11.0f));
            g.drawText(title, area.reduced(16, 12).removeFromTop(14), juce::Justification::centredLeft);
        }
        g.setColour(look::text);
        g.setFont(juce::FontOptions(12.0f));
        g.drawText("Input", inputLabel, juce::Justification::centredLeft);
        g.drawText("Output", outputLabel, juce::Justification::centredLeft);
    }

    void resized() override
    {
        auto area = getLocalBounds();
        cabCard = area.removeFromTop(112);
        area.removeFromTop(12);
        gainCard = area.removeFromBottom(150);
        area.removeFromBottom(12);
        automationCard = area;

        auto c = cabCard.reduced(16, 12);
        c.removeFromTop(20);
        cabName.setBounds(c.removeFromTop(24));
        c.removeFromTop(8);
        auto buttons = c.removeFromTop(30);
        loadIr.setBounds(buttons.removeFromLeft(buttons.getWidth() / 2 - 4));
        buttons.removeFromLeft(8);
        builtIn.setBounds(buttons);

        auto a = automationCard.reduced(16, 12);
        a.removeFromTop(20);
        automation.setBounds(a);

        auto gn = gainCard.reduced(16, 12);
        gn.removeFromTop(22);
        inputLabel = gn.removeFromTop(18);
        input.setBounds(gn.removeFromTop(26));
        gn.removeFromTop(8);
        outputLabel = gn.removeFromTop(18);
        output.setBounds(gn.removeFromTop(26));
    }

private:
    void chooseImpulse()
    {
        chooser = std::make_unique<juce::FileChooser>("Load a cabinet impulse response",
                                                      juce::File::getSpecialLocation(juce::File::userHomeDirectory),
                                                      "*.wav;*.aif;*.aiff;*.flac");
        juce::Component::SafePointer<SidePanel> safe(this);
        const uint32_t slot = cabSlot;
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [safe, slot](const juce::FileChooser& fc) {
                                 if (safe == nullptr || fc.getResult() == juce::File())
                                     return;
                                 const auto error = safe->processor.loadImpulseFile(slot, fc.getResult());
                                 if (error.isNotEmpty())
                                     juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                                                            "IR not loaded", error);
                                 safe->refresh();
                             });
    }

    SuperModelerProcessor& processor;
    uint32_t blockSlot = 0, cabSlot = 0;
    juce::Label cabName, automation;
    juce::TextButton loadIr{"Load IR..."}, builtIn{"Built-in"};
    juce::Slider input, output;
    std::unique_ptr<juce::SliderParameterAttachment> inputAttachment, outputAttachment;
    juce::Rectangle<int> cabCard, automationCard, gainCard, inputLabel, outputLabel;
    std::unique_ptr<juce::FileChooser> chooser;
};

// ---- Editor ----------------------------------------------------------------------------------

namespace
{
constexpr int headerHeight = 60, chainHeight = 168;
}

SuperModelerEditor::SuperModelerEditor(SuperModelerProcessor& p) : AudioProcessorEditor(p), processor(p)
{
    lookAndFeel = std::make_unique<look::LookAndFeel>();
    setLookAndFeel(lookAndFeel.get());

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
    chainView->onAdd = [this](juce::Rectangle<int> area) {
        showAddMenu({processor.getLayout().nodes.size(), -1, 0}, area);
    };
    chainView->onMenu = [this](const Selection& s, juce::Point<int> at) { showBlockMenu(s, at); };
    chainView->onDelete = [this] { removeSelected(); };
    chainViewport.setViewedComponent(chainView.get(), false);
    chainViewport.setScrollBarsShown(false, true);
    chainViewport.setScrollBarThickness(6);
    addAndMakeVisible(chainViewport);

    panel = std::make_unique<ParameterPanel>(processor);
    addAndMakeVisible(*panel);
    side = std::make_unique<SidePanel>(processor);
    addAndMakeVisible(*side);

    tunerView = std::make_unique<TunerView>(processor);
    addChildComponent(*tunerView);
    tunerButton.setClickingTogglesState(true);
    tunerButton.setTooltip("Tune up; the output is muted while the tuner is open");
    tunerButton.onClick = [this] {
        const bool on = tunerButton.getToggleState();
        tunerView->setVisible(on);
        panel->setVisible(!on);
        side->setVisible(!on);
    };
    addAndMakeVisible(tunerButton);

    previousPreset.onClick = [this] {
        processor.stepPreset(-1);
        select({});
    };
    nextPreset.onClick = [this] {
        processor.stepPreset(+1);
        select({});
    };
    savePreset.setColour(juce::TextButton::textColourOffId, look::accent);
    savePreset.onClick = [this] { saveToLibrary(); };
    presetOptions.setTooltip("Favourite, delete, import and export presets, blind mode");
    presetOptions.onClick = [this] { showPresetMenu(); };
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
                               static_cast<juce::Component*>(&presetOptions)})
        addAndMakeVisible(c);

    setResizable(true, true);
    setResizeLimits(960, 600, 2400, 1400);
    setSize(1200, 760);
    rebuild();
    startTimerHz(30);
}

SuperModelerEditor::~SuperModelerEditor()
{
    tunerView->setVisible(false); // stops the analysis and unmutes
    setLookAndFeel(nullptr);
}

void SuperModelerEditor::paint(juce::Graphics& g)
{
    g.fillAll(look::background);
    auto header = getLocalBounds().removeFromTop(headerHeight);
    g.setColour(look::header);
    g.fillRect(header);
    g.setColour(look::border);
    g.fillRect(header.removeFromBottom(1));

    // Logo.
    g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
    g.setColour(look::text);
    g.drawText("Super", 20, 0, 60, headerHeight, juce::Justification::centredLeft);
    const int superWidth = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), "Super");
    g.setColour(look::accent);
    g.drawText("Modeler", 20 + superWidth, 0, 90, headerHeight, juce::Justification::centredLeft);

    // Chain strip and its caption.
    auto chainArea = getLocalBounds().withTrimmedTop(headerHeight).removeFromTop(chainHeight);
    g.setColour(look::strip);
    g.fillRect(chainArea);
    g.setColour(look::border);
    g.fillRect(chainArea.removeFromBottom(1));
    g.setColour(look::dim);
    g.setFont(juce::FontOptions(11.0f));
    g.drawText(juce::String(juce::CharPointer_UTF8("SIGNAL CHAIN \xc2\xb7 drag a block to move it, click its light to switch it, right-click for more")),
               chainArea.reduced(20, 0).removeFromTop(34), juce::Justification::centredLeft);

    // Meters: IN and OUT bars with their level in dB.
    auto meters = meterArea;
    for (const auto& [name, db] : {std::pair{"IN", inputLevelDb}, std::pair{"OUT", outputLevelDb}})
    {
        auto row = meters.removeFromTop(meters.getHeight() / (name[0] == 'I' ? 2 : 1));
        auto text = row.removeFromTop(12);
        g.setColour(look::dim);
        g.setFont(juce::FontOptions(10.0f));
        g.drawText(name, text, juce::Justification::centredLeft);
        g.drawText(db > -90.0f ? juce::String(juce::roundToInt(db)) + " dB" : juce::String("-inf"), text,
                   juce::Justification::centredRight);
        auto bar = row.removeFromTop(6).toFloat();
        g.setColour(look::border);
        g.fillRoundedRectangle(bar, 3.0f);
        const float fill = juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 60.0f);
        g.setColour(db > -1.0f ? juce::Colour(0xffd96a5a) : (db > -12.0f ? look::accent : look::good));
        g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * fill), 3.0f);
    }
}

void SuperModelerEditor::resized()
{
    auto area = getLocalBounds();
    auto header = area.removeFromTop(headerHeight).reduced(20, 12);
    header.removeFromLeft(140); // logo
    previousPreset.setBounds(header.removeFromLeft(36));
    header.removeFromLeft(6);
    presetMenu.setBounds(header.removeFromLeft(300));
    header.removeFromLeft(6);
    nextPreset.setBounds(header.removeFromLeft(36));
    header.removeFromLeft(8);
    savePreset.setBounds(header.removeFromLeft(70));
    header.removeFromLeft(6);
    presetOptions.setBounds(header.removeFromLeft(40));
    meterArea = header.removeFromRight(130).withSizeKeepingCentre(130, 34);
    header.removeFromRight(16);
    tunerButton.setBounds(header.removeFromRight(90));

    auto chainArea = area.removeFromTop(chainHeight);
    chainArea.removeFromTop(30);
    chainViewport.setBounds(chainArea.withTrimmedBottom(4));
    chainView->setSize(std::max(chainView->getWidth(), chainViewport.getWidth()), chainViewport.getHeight() - 6);

    auto main = area.reduced(20, 16);
    tunerView->setBounds(main);
    side->setBounds(main.removeFromRight(260));
    main.removeFromRight(16);
    panel->setBounds(main);
}

void SuperModelerEditor::timerCallback()
{
    if (shownPresetVersion != processor.getPresetVersion())
        refreshPresetMenu();
    if (shownLayoutVersion != processor.getLayoutVersion())
        rebuild();
    panel->refresh();
    if (!chainView->isDragging())
        chainView->setLayout(processor.getLayout(), selection); // on/off may follow automation

    // Meters fall about 30 dB a second.
    auto update = [](float& shown, float peak) {
        const float db = peak > 1e-5f ? juce::Decibels::gainToDecibels(peak) : -100.0f;
        shown = std::max(db, shown - 1.0f);
    };
    update(inputLevelDb, processor.takeInputPeak());
    update(outputLevelDb, processor.takeOutputPeak());
    repaint(meterArea.expanded(2));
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
    side->setBlock(selection.slotId);
}

void SuperModelerEditor::select(const Selection& s)
{
    selection = s;
    rebuild();
}

void SuperModelerEditor::removeSelected()
{
    const auto* ref = sm::chain::findBlock(processor.getLayout(), selection.slotId);
    if (ref == nullptr || ref->typeId == sm::blocks::mixerTypeId)
        return;
    processor.removeBlock(selection.slotId);
    select({});
}

sm::ChainPosition SuperModelerEditor::positionAfter(const Selection& s) const
{
    const auto& layout = processor.getLayout();
    if (s.emptyPath)
        return {s.node, s.path, 0};
    const auto* ref = sm::chain::findBlock(layout, s.slotId);
    if (ref == nullptr)
        return {layout.nodes.size(), -1, 0};
    if (ref->typeId == sm::blocks::mixerTypeId)
        return {s.node + 1, -1, 0}; // after the split
    const auto pos = sm::chain::positionOf(layout, s.slotId);
    if (pos->path < 0)
        return {pos->node + 1, -1, 0};
    return {pos->node, pos->path, pos->index + 1};
}

void SuperModelerEditor::showAddMenu(const sm::ChainPosition& at, juce::Rectangle<int> screenArea)
{
    juce::PopupMenu menu;
    std::map<sm::BlockCategory, juce::PopupMenu> byCategory;
    const auto& types = sm::blocks::blockTypes();
    for (size_t i = 0; i < types.size(); ++i)
        byCategory[types[i].category].addItem(static_cast<int>(i) + 1, types[i].name);
    for (auto& [category, sub] : byCategory)
        menu.addSubMenu(sm::toString(category), sub);
    menu.addSeparator();
    menu.addItem(1000, "A/B split");

    juce::Component::SafePointer<SuperModelerEditor> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(screenArea), [safe, at](int result) {
        if (safe == nullptr || result <= 0)
            return;
        if (result == 1000)
        {
            safe->processor.addSplit(at.path < 0 ? at.node : at.node + 1);
            safe->rebuild();
            return;
        }
        const auto& info = sm::blocks::blockTypes()[static_cast<size_t>(result - 1)];
        const auto slot = safe->processor.addBlock(info.typeId, at);
        if (slot != 0)
            safe->select({slot, 0, -1, false});
    });
}

void SuperModelerEditor::showBlockMenu(const Selection& s, juce::Point<int> screenPosition)
{
    const auto& layout = processor.getLayout();
    const auto* ref = sm::chain::findBlock(layout, s.slotId);
    const bool mixer = ref != nullptr && ref->typeId == sm::blocks::mixerTypeId;
    const bool inSplit = s.node < layout.nodes.size() && layout.nodes[s.node].kind == sm::ChainNode::Kind::Split;

    juce::PopupMenu menu;
    if (ref != nullptr && !mixer)
    {
        menu.addItem(1, ref->store->enabled.load() ? "Switch off" : "Switch on");
        menu.addItem(2, "Remove");
    }
    menu.addItem(3, "Add block after...");
    if (inSplit)
        menu.addItem(4, "Remove split (keep path A)");

    juce::Component::SafePointer<SuperModelerEditor> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({screenPosition.x, screenPosition.y, 1, 1}),
                       [safe, s, screenPosition](int result) {
                           if (safe == nullptr)
                               return;
                           auto& proc = safe->processor;
                           switch (result)
                           {
                           case 1:
                               if (const auto* r = sm::chain::findBlock(proc.getLayout(), s.slotId))
                                   proc.setBlockEnabled(s.slotId, !r->store->enabled.load());
                               safe->rebuild();
                               break;
                           case 2: safe->removeSelected(); break;
                           case 3:
                               safe->showAddMenu(safe->positionAfter(s), {screenPosition.x, screenPosition.y, 1, 1});
                               break;
                           case 4:
                               proc.removeSplit(s.node);
                               safe->select({});
                               break;
                           default: break;
                           }
                       });
}

void SuperModelerEditor::showPresetMenu()
{
    const auto current = processor.getCurrentPresetIndex();
    const auto& entries = processor.getPresetLibrary().entries();
    const bool favourite = current && processor.getPresetLibrary().isFavourite(*current);
    juce::PopupMenu menu;
    menu.addItem(1, "Favourite", current.has_value(), favourite);
    menu.addItem(2, "Delete preset...", current && !entries[*current].factory);
    menu.addItem(6, "Show preset folder");
    menu.addSeparator();
    menu.addItem(3, "Import preset file...");
    menu.addItem(4, "Export preset file...");
    menu.addSeparator();
    menu.addItem(5, "Blind mode (hide model names)", true, processor.isBlindMode());

    juce::Component::SafePointer<SuperModelerEditor> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(presetOptions), [safe, current, favourite](int result) {
        if (safe == nullptr)
            return;
        switch (result)
        {
        case 1:
            if (current)
                safe->processor.getPresetLibrary().setFavourite(*current, !favourite);
            safe->refreshPresetMenu();
            break;
        case 2: safe->deleteFromLibrary(); break;
        case 3: safe->loadPresetFile(); break;
        case 4: safe->savePresetFile(); break;
        case 5:
            safe->processor.setBlindMode(!safe->processor.isBlindMode());
            safe->rebuild();
            break;
        case 6:
        {
            const juce::File folder(safe->processor.getPresetLibrary().getUserFolder().string());
            folder.createDirectory();
            folder.startAsProcess();
            break;
        }
        default: break;
        }
    });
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
