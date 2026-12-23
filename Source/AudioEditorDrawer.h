#pragma once
#include "AudioEditorPanel.h"

// D73: the Audio functions drawer of the audio editor, D102's anatomy with its Markers and Quantize sections and
// D75's Stretch section. Its own header so the window checks reach its controls.
namespace composer
{
// ---- The Audio functions drawer -----------------------------------------------------------------

struct AudioEditorPanel::Drawer final : juce::Component, private juce::ScrollBar::Listener
{
    static constexpr int gridValues[] { 1, 2, 4, 8, 16, 32, 64 };
    static constexpr int rowHeight = 28, padX = 10, captionWidth = 64;
    explicit Drawer(AudioEditorPanel& p) : owner(p)
    {
        for (auto* b : { &warpButton, &sliceButton })
        {
            b->setColour(juce::TextButton::buttonOnColourId, palette::content);
            addAndMakeVisible(b);
        }
        warpButton.onClick = [this] { slice = false; refresh(); owner.previewQuantize(); };
        sliceButton.onClick = [this] { slice = true; refresh(); owner.previewQuantize(); };
        for (int i = 0; i < 7; ++i) gridBox.addItem("1/" + juce::String(gridValues[i]), i + 1);
        gridBox.setTitle("Grid");
        gridBox.onChange = [this] { settings.value = gridValues[std::max(0, gridBox.getSelectedId() - 1)]; owner.previewQuantize(); };
        addAndMakeVisible(gridBox);
        triplet.onClick = [this] { settings.feel = settings.feel == grid::Feel::triplet ? grid::Feel::straight : grid::Feel::triplet; refresh(); owner.previewQuantize(); };
        dotted.onClick = [this] { settings.feel = settings.feel == grid::Feel::dotted ? grid::Feel::straight : grid::Feel::dotted; refresh(); owner.previewQuantize(); };
        addAndMakeVisible(triplet);
        addAndMakeVisible(dotted);
        percent(strength, "Strength", 100, [this](double v) { settings.strength = v / 100.0; owner.previewQuantize(); });
        percent(swing, "Swing", 0, [this](double v) { settings.swing = v / 100.0; owner.previewQuantize(); });
        percent(window, "Window", 100, [this](double v) { settings.window = v / 100.0; owner.previewQuantize(); });
        percent(deadZone, "Dead zone", 0, [this](double v) { settings.deadZone = v / 100.0; owner.previewQuantize(); });
        // The threshold lane's level, the same value as its dashed pair (dragging either moves the other).
        threshold.setRange(audioQuantise::minimumThresholdDb, 0, 0.1);
        style::makeValueSlider(threshold, audioQuantise::defaultThresholdDb, false);
        threshold.setTitle("Threshold");
        threshold.textFromValueFunction = [](double v) { return juce::String(v, 1).replace("-", juce::String::fromUTF8("\xe2\x88\x92")) + " dB"; };
        threshold.valueFromTextFunction = [](const juce::String& text) { return text.replace(juce::String::fromUTF8("\xe2\x88\x92"), "-").getDoubleValue(); };
        threshold.setValue(audioQuantise::defaultThresholdDb, juce::dontSendNotification);
        threshold.onDragStart = [this] { dragFromDb = threshold.getValue(); owner.session.holdWarpRenders(true); };
        threshold.onValueChange = [this]
        {
            if (threshold.isMouseButtonDown()) owner.showThreshold(threshold.getValue());
            else if (const auto lane = owner.thresholdLane()) owner.commitThreshold(owner.session.transientThreshold(owner.lanes[*lane].part), threshold.getValue());
        };
        threshold.onDragEnd = [this] { owner.commitThreshold(dragFromDb, threshold.getValue()); };
        addAndMakeVisible(threshold);
        findButton.setTooltip("Detect this selection's transients again; hand edits are kept");
        findButton.onClick = [this] { owner.findMarkers(); };
        sliceMarkersButton.setTooltip("Cut the parts at every marker, nothing moves");
        sliceMarkersButton.onClick = [this] { owner.sliceAtMarkers(); };
        addAndMakeVisible(findButton);
        addAndMakeVisible(sliceMarkersButton);
        crossfade.setRange(1, 50, 1);
        style::makeValueSlider(crossfade, 5, false);
        crossfade.setTitle("Crossfade");
        crossfade.textFromValueFunction = [](double v) { return juce::String(juce::roundToInt(v)) + " ms"; };
        crossfade.setValue(5, juce::dontSendNotification);
        crossfade.onValueChange = [this] { crossfadeMs = crossfade.getValue(); owner.previewQuantize(); };
        addChildComponent(crossfade);
        cancelButton.onClick = [this] { owner.cancelPreview(); };
        applyButton.onClick = [this] { owner.quantize(); };
        applyButton.setColour(juce::TextButton::buttonOnColourId, palette::content);
        addChildComponent(cancelButton);
        addAndMakeVisible(applyButton);
        // D75: the shown parts' stretch mode, the part menu's Stretch Mode rows under it.
        modeButton.setTooltip("The stretch mode of the selected audio parts");
        modeButton.onClick = [this]
        {
            if (!owner.stretchModeMenu) return;
            auto menu = owner.stretchModeMenu();
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&modeButton));
        };
        addAndMakeVisible(modeButton);
        // Taller than the panel, the drawer scrolls (wheel, or the bar at the right), as the lanes do.
        bar.addListener(this);
        bar.setAutoHide(false);
        addChildComponent(bar);
        settings.value = 16;
        refresh();
    }
    void percent(juce::Slider& slider, const juce::String& name, double initial, std::function<void(double)> set)
    {
        slider.setRange(0, 100, 1);
        style::makeValueSlider(slider, initial, false);
        slider.setTitle(name);
        slider.textFromValueFunction = [](double v) { return juce::String(juce::roundToInt(v)) + " %"; };
        slider.setValue(initial, juce::dontSendNotification);
        slider.onValueChange = [&slider, set] { set(slider.getValue()); };
        addAndMakeVisible(slider);
    }
    // Follows the threshold lane (a line drag, an undo, a new focus); never while the slider itself is dragged.
    void showThreshold()
    {
        const auto lane = owner.thresholdLane();
        threshold.setEnabled(lane.has_value());
        if (lane && !threshold.isMouseButtonDown())
            threshold.setValue(owner.session.transientThreshold(owner.lanes[*lane].part), juce::dontSendNotification);
    }
    void refresh()
    {
        warpButton.setToggleState(!slice, juce::dontSendNotification);
        sliceButton.setToggleState(slice, juce::dontSendNotification);
        gridBox.setSelectedId(1 + static_cast<int>(std::find(std::begin(gridValues), std::end(gridValues), settings.value) - std::begin(gridValues)), juce::dontSendNotification);
        triplet.setToggleState(settings.feel == grid::Feel::triplet, juce::dontSendNotification);
        dotted.setToggleState(settings.feel == grid::Feel::dotted, juce::dontSendNotification);
        crossfade.setVisible(slice);
        cancelButton.setVisible(previewing);
        applyButton.setToggleState(previewing, juce::dontSendNotification);
        // Quantize needs markers: dimmed without them.
        for (juce::Component* c : std::initializer_list<juce::Component*> { &warpButton, &sliceButton, &gridBox, &triplet, &dotted, &strength, &swing, &window, &deadZone, &crossfade, &applyButton })
            c->setEnabled(hasMarkers);
        sliceMarkersButton.setEnabled(hasMarkers);
        modeButton.setButtonText(modeText + juce::String::fromUTF8(" ▾"));
        modeButton.setEnabled(stretchAvailable);
        resized();
        repaint();
    }
    void paint(juce::Graphics& g) override
    {
        g.fillAll(palette::surface);
        g.setColour(palette::divider);
        g.fillRect(getWidth() - 1, 0, 1, getHeight());
        g.setOrigin(0, -scroll); // the content scrolls; the layout is in its coordinates
        g.setColour(palette::text);
        g.setFont(style::font(13.0f).boldened());
        g.drawText("Audio functions", padX, 8, getWidth() - 2 * padX, 22, juce::Justification::centredLeft);
        g.setColour(targetAny ? palette::accent : palette::secondary);
        g.setFont(style::font(11.0f));
        g.drawText(target, padX, 30, getWidth() - 2 * padX, 18, juce::Justification::centredLeft);
        g.setColour(palette::divider);
        g.fillRect(padX, 52, getWidth() - 2 * padX, 1);
        style::drawIcon(g, style::Icon::chevronDown, { static_cast<float>(padX), 60.0f, 12.0f, 12.0f }, palette::secondary);
        g.setColour(palette::text);
        g.setFont(style::font(style::metrics::small).boldened());
        g.drawText("Markers", padX + 18, 52, 120, rowHeight, juce::Justification::centredLeft);
        g.setColour(palette::divider);
        g.fillRect(padX, quantizeY, getWidth() - 2 * padX, 1);
        style::drawIcon(g, style::Icon::chevronDown, { static_cast<float>(padX), quantizeY + 8.0f, 12.0f, 12.0f }, palette::secondary);
        g.setColour(hasMarkers ? palette::text : palette::secondary);
        g.setFont(style::font(style::metrics::small).boldened());
        g.drawText("Quantize", padX + 18, quantizeY, 120, rowHeight, juce::Justification::centredLeft);
        if (previewing)
        {
            g.setColour(palette::accent);
            g.setFont(style::font(style::metrics::small).boldened());
            g.drawText("PREVIEW", padX, quantizeY, getWidth() - 2 * padX, rowHeight, juce::Justification::centredRight);
        }
        g.setColour(palette::secondary);
        g.setFont(style::font(11.0f));
        g.drawText(markerCount, padX, countY, getWidth() - 2 * padX, 18, juce::Justification::centredLeft);
        g.setColour(palette::secondary);
        g.setFont(style::font(11.0f));
        for (const auto& [name, y] : captions) g.drawText(name, padX, y, captionWidth, rowHeight, juce::Justification::centredLeft);
        if (!guidesRow.isEmpty())
        {
            // The lanes' Guide toggles choose; this row only names them.
            g.setColour(guides.isEmpty() ? palette::secondary : palette::text);
            g.drawText(guides.isEmpty() ? juce::String("None") + audioEditor::middot() + "each on its own" : guides.joinIntoString(", "),
                       guidesRow, juce::Justification::centredLeft, true);
        }
        g.drawFittedText(hasMarkers ? readout : juce::String("Find or add markers first."), padX, readoutY, getWidth() - 2 * padX, 30, juce::Justification::topLeft, 2);
        // D75: Stretch.
        g.setColour(palette::divider);
        g.fillRect(padX, stretchY, getWidth() - 2 * padX, 1);
        style::drawIcon(g, style::Icon::chevronDown, { static_cast<float>(padX), stretchY + 8.0f, 12.0f, 12.0f }, palette::secondary);
        g.setColour(stretchAvailable ? palette::text : palette::secondary);
        g.setFont(style::font(style::metrics::small).boldened());
        g.drawText("Stretch", padX + 18, stretchY, 120, rowHeight, juce::Justification::centredLeft);
        g.setFont(style::font(12.0f));
        g.setColour(palette::text);
        g.drawText(stretchText, stretchRow, juce::Justification::centredLeft, true);
        g.setColour(palette::secondary);
        g.setFont(style::font(11.0f));
        const auto textX = padX + captionWidth, textWidth = getWidth() - 2 * padX - captionWidth;
        g.drawFittedText(engineText, textX, engineY, textWidth, 30, juce::Justification::topLeft, 2);
        if (preparingText.isNotEmpty())
        {
            g.drawText(preparingText, textX, preparingY, textWidth, 16, juce::Justification::centredLeft, true);
            const auto bar = juce::Rectangle<float>(static_cast<float>(textX), preparingY + 19.0f, static_cast<float>(textWidth), 3.0f);
            g.setColour(palette::field);
            g.fillRoundedRectangle(bar, 1.5f);
            g.setColour(palette::accent);
            g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * juce::jlimit(0.0f, 1.0f, prepared)), 1.5f);
            g.setColour(palette::secondary);
            g.drawText("Plays the previous audio until ready.", textX, preparingY + 26, textWidth, 16, juce::Justification::centredLeft, true);
        }
    }
    void resized() override
    {
        captions.clear();
        int y = 52 + rowHeight;
        const auto control = [&](const juce::String& caption) { captions.push_back({ caption, y }); auto r = juce::Rectangle<int>(padX + captionWidth, y + 3, getWidth() - 2 * padX - captionWidth, rowHeight - 6); y += rowHeight; return r; };
        // Markers: find them, the guides, the threshold and the count, cut at them.
        findButton.setBounds(control("Find").removeFromLeft(96));
        guidesRow = owner.parts.size() > 1 ? control("Guides") : juce::Rectangle<int>();
        threshold.setBounds(control("Threshold"));
        countY = y;
        y += 20;
        sliceMarkersButton.setBounds(control("Cut").removeFromLeft(112));
        // Quantize: puts the markers on the grid.
        y += 6;
        quantizeY = y;
        y += rowHeight;
        auto method = control("Method");
        warpButton.setBounds(method.removeFromLeft(58));
        method.removeFromLeft(4);
        sliceButton.setBounds(method.removeFromLeft(58));
        auto gridRow = control("Grid");
        gridBox.setBounds(gridRow.removeFromLeft(64));
        gridRow.removeFromLeft(4);
        triplet.setBounds(gridRow.removeFromLeft(24));
        gridRow.removeFromLeft(2);
        dotted.setBounds(gridRow.removeFromLeft(24));
        strength.setBounds(control("Strength"));
        swing.setBounds(control("Swing"));
        window.setBounds(control("Window"));
        deadZone.setBounds(control("Dead zone"));
        if (crossfade.isVisible()) crossfade.setBounds(control("Crossfade"));
        readoutY = y + 4;
        y += 36;
        applyButton.setBounds(getWidth() - padX - 64, y, 64, 24);
        cancelButton.setBounds(applyButton.getX() - 70, y, 64, 24);
        // D75 Stretch: the mode, the stretch, the engine and the preparing line.
        y += 24 + 12;
        stretchY = y;
        y += rowHeight;
        modeButton.setBounds(control("Mode"));
        stretchRow = control("Stretch");
        engineY = y + 2;
        y += 32;
        preparingY = y;
        if (preparingText.isNotEmpty()) y += 44;
        contentHeight = y + 10;
        scroll = std::clamp(scroll, 0, std::max(0, contentHeight - getHeight()));
        for (auto* child : getChildren())
            if (child != &bar) child->setTopLeftPosition(child->getX(), child->getY() - scroll);
        const bool overflow = contentHeight > getHeight();
        bar.setVisible(overflow);
        bar.setBounds(getWidth() - 9, 0, 8, getHeight());
        bar.setRangeLimits(0, contentHeight, juce::dontSendNotification);
        bar.setCurrentRange(scroll, getHeight(), juce::dontSendNotification);
    }
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
    {
        if (contentHeight <= getHeight()) return;
        scroll -= juce::roundToInt(wheel.deltaY * 300.0f);
        resized();
        repaint();
    }
    void scrollBarMoved(juce::ScrollBar*, double start) override
    {
        scroll = juce::roundToInt(start);
        resized();
        repaint();
    }

    AudioEditorPanel& owner;
    juce::TextButton warpButton { "Warp" }, sliceButton { "Slice" }, cancelButton { "Cancel" }, applyButton { "Apply" },
                     findButton { "Find markers" }, sliceMarkersButton { "Slice at markers" }, modeButton;
    // D75, set by the panel (describeStretch).
    juce::String modeText = "None", stretchText, engineText, preparingText;
    float prepared = 0;
    bool stretchAvailable = false;
    int stretchY = 0, engineY = 0, preparingY = 0;
    juce::Rectangle<int> stretchRow;
    juce::ComboBox gridBox;
    style::GlyphToggle triplet { style::Icon::triplet, "Triplet" }, dotted { style::Icon::dotted, "Dotted" };
    juce::Slider threshold, strength, swing, window, deadZone, crossfade;
    midifn::QuantizeSettings settings;
    double crossfadeMs = 5, dragFromDb = audioQuantise::defaultThresholdDb;
    bool slice = false, previewing = false, targetAny = false, hasMarkers = false;
    juce::String markerCount; // "9 markers · 3 below the threshold", set by the panel
    int countY = 0, quantizeY = 0;
    juce::String target = "Nothing to process", readout;
    std::vector<std::pair<juce::String, int>> captions;
    juce::StringArray guides; // the guide lanes' tracks, set by the panel
    juce::Rectangle<int> guidesRow;
    int readoutY = 0, scroll = 0, contentHeight = 0;
    juce::ScrollBar bar { true };
};

}
