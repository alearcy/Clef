#include "AutomationControls.h"
#include "ComposerTheme.h"
#include "AutomationLane.h"
#include "Commands.h"

namespace composer
{
AutomationLaneHeader::AutomationLaneHeader()
{
    for (auto* button : std::initializer_list<juce::Button*> { &name, &read, &hide, &region, &trackMode })
    {
        addAndMakeVisible(*button);
        button->setWantsKeyboardFocus(true);
    }
    addAndMakeVisible(value);
    value.setJustificationType(juce::Justification::centredRight);
    value.setFont(style::font(style::metrics::small));
    value.setColour(juce::Label::textColourId, palette::secondary);
    value.setInterceptsMouseClicks(false, false);
    // R lights peacock when the lane reads its curve.
    read.setColour(juce::TextButton::buttonOnColourId, style::colours::peacock);
    read.setColour(juce::TextButton::buttonColourId, palette::field);
    region.setConnectedEdges(juce::Button::ConnectedOnRight);
    trackMode.setConnectedEdges(juce::Button::ConnectedOnLeft);
    trackMode.setColour(juce::TextButton::buttonOnColourId, style::colours::peacock);
    region.setColour(juce::TextButton::buttonOnColourId, style::colours::peacock);
    trackMode.setToggleState(true, juce::dontSendNotification);
    region.onClick = [this] { if (onMode) onMode(true); };
    trackMode.onClick = [this] { if (onMode) onMode(false); };
    name.onClick = [this] { if (onPicker) onPicker(); };
    read.onClick = [this] { if (onRead) onRead(); };
    hide.onClick = [this] { if (onHide) onHide(); };
}

void AutomationLaneHeader::FlatButton::paintButton(juce::Graphics& g, bool over, bool down)
{
    const auto colour = !isEnabled() ? palette::disabled : over || down ? palette::text : close ? palette::secondary : palette::text;
    if (close)
    {
        style::drawIcon(g, style::Icon::close, getLocalBounds().toFloat().withSizeKeepingCentre(12, 12), colour);
        return;
    }
    g.setColour(colour);
    g.setFont(style::font(12.0f));
    style::drawMenuCaption(g, getButtonText(), getLocalBounds(), juce::Justification::centredLeft, colour);
    if (style::showsFocusRing(*this))
    {
        g.setColour(palette::accent);
        g.drawRect(getLocalBounds(), 1);
    }
}

void AutomationLaneHeader::show(const juce::ValueTree& t, const juce::String& k, const juce::String& text, juce::Colour colour,
                                bool reads, bool hasCurve, bool regionMode, const juce::String& current)
{
    track = t; key = k; stripe = colour;
    region.setToggleState(regionMode, juce::dontSendNotification);
    trackMode.setToggleState(!regionMode, juce::dontSendNotification);
    name.setButtonText(text + juce::String::fromUTF8(" \xe2\x96\xbe"));
    name.setTitle(text + ": choose the lane's parameter");
    read.setToggleState(reads && hasCurve, juce::dontSendNotification);
    read.setEnabled(hasCurve);
    value.setText(current, juce::dontSendNotification);
    repaint();
}

void AutomationLaneHeader::setValue(const juce::String& text, bool writing)
{
    if (value.getText() != text) value.setText(text, juce::dontSendNotification);
    value.setColour(juce::Label::textColourId, writing ? palette::danger : palette::secondary);
}

void AutomationLaneHeader::setShortcuts(const juce::String& readKey, const juce::String& hideKey, const juce::String& modeKey)
{
    const auto with = [](juce::String text, const juce::String& shortcut) { return shortcut.isEmpty() ? text : text + " (" + shortcut + ")"; };
    region.setTooltip(with("Region: points live in the part under them and travel with it", modeKey));
    trackMode.setTooltip(with("Track: points ignore parts", modeKey));
    region.setTitle("Region automation");
    trackMode.setTitle("Track automation");
    read.setTooltip(with(read.isEnabled() ? (read.getToggleState() ? "Lane read on: the curve plays" : "Lane read off: the curve is ignored")
                                          : "Lane read: draw a curve first", readKey));
    hide.setTooltip(with("Hide lane (the curve keeps playing)", hideKey));
    read.setTitle(read.getTooltip());
    hide.setTitle("Hide lane");
}

void AutomationLaneHeader::paint(juce::Graphics& g)
{
    g.fillAll(style::colours::automationHeader);
    if (!stripe.isTransparent())
    {
        g.setColour(stripe);
        g.fillRect(0, 0, 4, getHeight());
    }
}

void AutomationLaneHeader::resized()
{
    // Down to a 20 px header (a Micro lane): one row, tighter padding; segments go first when space is short.
    auto area = getLocalBounds().withTrimmedLeft(20).withTrimmedRight(6).reduced(0, getHeight() < 30 ? 1 : 4);
    const bool twoRows = getHeight() >= 48;
    auto top = twoRows ? area.removeFromTop(20) : area.withSizeKeepingCentre(area.getWidth(), 20);
    hide.setBounds(top.removeFromRight(18));
    top.removeFromRight(2);
    read.setBounds(top.removeFromRight(20).reduced(0, 1));
    top.removeFromRight(4);
    if (!twoRows)
    {
        value.setVisible(false);
        const bool segments = top.getWidth() >= 150;
        region.setVisible(segments);
        trackMode.setVisible(segments);
        if (segments)
        {
            trackMode.setBounds(top.removeFromRight(40).reduced(0, 1));
            region.setBounds(top.removeFromRight(46).reduced(0, 1));
            top.removeFromRight(4);
        }
        name.setBounds(top);
        return;
    }
    name.setBounds(top);
    region.setVisible(true);
    trackMode.setVisible(true);
    auto bottom = area.removeFromBottom(18);
    region.setBounds(bottom.removeFromLeft(46));
    trackMode.setBounds(bottom.removeFromLeft(40));
    value.setVisible(true);
    value.setBounds(bottom);
}

void AutomationLaneHeader::mouseDown(const juce::MouseEvent& e)
{
    if (onFocus) onFocus();
    if (e.mods.isPopupMenu() && onMenu) onMenu(e.getScreenPosition());
}

//==============================================================================
AutomationPicker::AutomationPicker(std::vector<ProjectSession::AutomationTarget> all, const juce::String& lastTouchedText)
    : targets(std::move(all))
{
    addAndMakeVisible(search);
    search.setTextToShowWhenEmpty("Search parameters", palette::disabled);
    search.setTitle("Search parameters");
    search.onTextChange = [this] { filter(); };
    search.onReturnKey = [this]
    {
        for (int i = 0; i < static_cast<int>(rows.size()); ++i)
            if (!rows[static_cast<size_t>(i)].caption) { choose(i); return; }
    };
    addAndMakeVisible(list);
    list.setRowHeight(22);
    list.setColour(juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    list.setTitle("Automatable parameters");
    // "Last touched" chooses the parameter moved most recently by hand on this channel.
    for (const auto& target : targets)
        if (target.key == lastTouchedText) lastTouchedKey = target.key;
    addChildComponent(lastTouched);
    if (lastTouchedKey.isNotEmpty())
        for (const auto& target : targets)
            if (target.key == lastTouchedKey)
            {
                lastTouched.setButtonText("Last touched: " + (target.group == "Channel" ? target.name : target.group + juce::String::fromUTF8(" \xe2\x80\xba ") + target.name));
                lastTouched.setVisible(true);
                lastTouched.onClick = [this] { if (onChoose) onChoose(lastTouchedKey); };
            }
    filter();
    setSize(300, 360);
}

void AutomationPicker::setSearch(const juce::String& text) { search.setText(text, true); filter(); }

void AutomationPicker::filter()
{
    rows.clear();
    const auto words = juce::StringArray::fromTokens(search.getText().toLowerCase(), " ", "");
    juce::String group;
    for (const auto& target : targets)
    {
        const auto haystack = (target.group + " " + target.name).toLowerCase();
        bool match = true;
        for (const auto& word : words) match &= word.isEmpty() || haystack.contains(word);
        if (!match) continue;
        if (target.group != group) { group = target.group; rows.push_back({ true, group.toUpperCase(), {} }); }
        rows.push_back({ false, target.name, target.key, target.automated });
    }
    list.updateContent();
    list.repaint();
}

juce::StringArray AutomationPicker::visibleRows() const
{
    juce::StringArray result;
    for (const auto& row : rows) result.add((row.caption ? "#" : "") + row.text);
    return result;
}

void AutomationPicker::choose(int row)
{
    if (!juce::isPositiveAndBelow(row, static_cast<int>(rows.size()))) return;
    const auto& chosen = rows[static_cast<size_t>(row)];
    if (chosen.caption) return;
    if (onChoose) onChoose(chosen.key);
}

void AutomationPicker::paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (!juce::isPositiveAndBelow(row, static_cast<int>(rows.size()))) return;
    const auto& item = rows[static_cast<size_t>(row)];
    if (item.caption)
    {
        g.setColour(palette::secondary);
        g.setFont(style::font(style::metrics::small));
        g.drawText(item.text, 8, 0, width - 16, height, juce::Justification::bottomLeft, true);
        return;
    }
    if (selected)
    {
        g.setColour(style::colours::peacock);
        g.fillRoundedRectangle(juce::Rectangle<float>(0, 0, static_cast<float>(width), static_cast<float>(height)).reduced(2, 1), 2.0f);
    }
    g.setColour(palette::text);
    g.setFont(style::font(12.0f));
    g.drawText(item.text, 10, 0, width - 70, height, juce::Justification::centredLeft, true);
    if (item.automated)
    {
        g.setColour(selected ? palette::text : palette::accent);
        g.drawText(juce::String::fromUTF8("\xe2\x97\x8f curve"), width - 64, 0, 56, height, juce::Justification::centredRight, false);
    }
}

bool AutomationPicker::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::downKey && search.hasKeyboardFocus(false)) { list.grabKeyboardFocus(); list.selectRow(1); return true; }
    return false;
}

void AutomationPicker::paint(juce::Graphics& g) { g.fillAll(palette::surface); }

void AutomationPicker::resized()
{
    auto area = getLocalBounds().reduced(6);
    search.setBounds(area.removeFromTop(24));
    area.removeFromTop(4);
    if (lastTouched.isVisible()) { lastTouched.setBounds(area.removeFromBottom(24)); area.removeFromBottom(4); }
    list.setBounds(area);
}

//==============================================================================
AutomationPointEditor::AutomationPointEditor(const juce::String& v, const juce::String& p)
{
    for (auto* caption : { &valueCaption, &positionCaption })
    {
        addAndMakeVisible(*caption);
        caption->setFont(style::font(style::metrics::small));
        caption->setColour(juce::Label::textColourId, palette::secondary);
    }
    for (auto* field : { &value, &position })
    {
        addAndMakeVisible(*field);
        field->setFont(style::font(11.0f));
        field->onReturnKey = [this] { commit(); };
        field->onEscapeKey = [this] { if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss(); };
    }
    value.setText(v, false);
    position.setText(p, false);
    value.setTitle("Point value");
    position.setTitle("Point position");
    value.setSelectAllWhenFocused(true);
    position.setSelectAllWhenFocused(true);
    setSize(214, 32);
}

void AutomationPointEditor::commit()
{
    if (onCommit && onCommit(value.getText(), position.getText()))
        if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
}

void AutomationPointEditor::paint(juce::Graphics& g) { g.fillAll(palette::surface); }

void AutomationPointEditor::resized()
{
    auto area = getLocalBounds().reduced(4, 6);
    valueCaption.setBounds(area.removeFromLeft(34));
    value.setBounds(area.removeFromLeft(66));
    area.removeFromLeft(6);
    positionCaption.setBounds(area.removeFromLeft(20));
    position.setBounds(area);
}

//==============================================================================
ShapeMenuButton::ShapeMenuButton()
{
    setColour(juce::TextButton::buttonColourId, palette::field);
    setColour(juce::TextButton::textColourOffId, palette::text);
    setTooltip("The Shape tool's shape, and its period: how long one cycle lasts (Grid: one snap step)");
    setWantsKeyboardFocus(false);
    update();
}

void ShapeMenuButton::update()
{
    const juce::String name = automationLane::shapeNames[static_cast<size_t>(automationLane::currentShape())];
    const auto period = automationLane::shapePeriodName(automationLane::currentShapePeriod());
    setButtonText("Shape: " + name + juce::String::fromUTF8(" \xc2\xb7 ") + period + juce::String::fromUTF8(" \xe2\x96\xbe"));
    setTitle("Shape: " + name + ", period " + period + ", choose the Shape tool's shape and period");
}

juce::PopupMenu ShapeMenuButton::menu() const
{
    juce::PopupMenu result;
    const auto current = static_cast<int>(automationLane::currentShape());
    for (int i = 0; i < static_cast<int>(automationLane::shapeNames.size()); ++i)
    {
        juce::PopupMenu::Item item(automationLane::shapeNames[static_cast<size_t>(i)]);
        item.itemID = command::shapeLine + i;
        // The board's 22 × 12 glyph of each shape.
        static const char* glyphs[] { "M1 10 L21 2", "M1 10 L11 2 L11 10 L21 2", "M1 6 C4 0 7 0 11 6 C15 12 18 12 21 6",
                                      "M1 10 L6 2 L11 10 L16 2 L21 10", "M1 10 V2 H6 V10 H11 V2 H16 V10 H21", "M1 10 L6 2 V10 L11 2 V10 L16 2 V10 L21 2" };
        auto glyph = std::make_unique<juce::DrawablePath>();
        glyph->setPath(juce::Drawable::parseSVGPath(glyphs[i]));
        glyph->setFill(juce::FillType(juce::Colours::transparentBlack));
        glyph->setStrokeFill(palette::text);
        glyph->setStrokeThickness(1.3f);
        item.image = std::move(glyph);
        item.isTicked = i == current;
        if (shortcut) if (const auto keys = shortcut(item.itemID); keys.isNotEmpty()) item.shortcutKeyDescription = keys;
        result.addItem(std::move(item));
    }
    // The period: the grid, or a value of its own (straight or triplet).
    result.addSectionHeader("Period");
    const auto& period = automationLane::currentShapePeriod();
    const auto add = [&](int id, const juce::String& text, bool ticked, bool enabled = true)
    {
        juce::PopupMenu::Item item(text);
        item.itemID = id;
        item.isTicked = ticked;
        item.isEnabled = enabled;
        if (shortcut) if (const auto keys = shortcut(id); keys.isNotEmpty()) item.shortcutKeyDescription = keys;
        result.addItem(std::move(item));
    };
    add(command::shapePeriodGrid, "Grid", period.value < 0);
    for (size_t i = 0; i < automationLane::shapePeriodValues.size(); ++i)
    {
        const auto value = automationLane::shapePeriodValues[i];
        add(command::shapePeriodBar + static_cast<int>(i), value == grid::bar ? juce::String("Bar") : grid::name(value, grid::Feel::straight),
            period.value == value);
    }
    add(command::shapePeriodTriplet, "Triplet", period.triplet && period.value > 0, period.value > 0);
    return result;
}

void ShapeMenuButton::clicked()
{
    juce::Component::SafePointer<ShapeMenuButton> safe(this);
    menu().showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [safe](int chosen)
    {
        if (safe != nullptr && chosen > 0 && safe->onCommand) safe->onCommand(chosen);
    });
}
}
