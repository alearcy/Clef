#include "ChannelStrip.h"
#include <ComposerStyleChannel.h>
#include "MenuAnchor.h"
#include "MonitorButtonState.h"
#include "TrackDisable.h"
#include "TrackIcons.h"
#include <cmath>

namespace composer
{
namespace
{
constexpr int gutter = 8, headingHeight = 16, columnGap = 6;
constexpr int faderMinimumHeight = 208;
constexpr int knobSize = 34, knobColumn = 36, iconSize = 22, captionColumn = 62;
// D109: the narrow column's rows follow the mixer strip.
constexpr int columnGutter = 5, groupGap = style::metrics::sectionGap, rowHeight = 20, powerColumn = 14;
constexpr int sendKnobColumn = 24, placementColumnSend = 12;
const juce::StringArray sectionNames { "Track", "Input", "Trim", "Inserts", "Sends", "Automation", "Pan", "Output" };
size_t sectionOf(const juce::String& heading)
{
    const int found = sectionNames.indexOf(heading.upToFirstOccurrenceOf(" ", false, false));
    jassert(found >= 0);
    return static_cast<size_t>(found + 1);
}
// The header's Track heading is written; the column's sections are set apart by space alone.
int headingSize(size_t section) { return section == 1 ? headingHeight : groupGap; }

style::ChannelRole paintRole(ProjectSession::TrackRole role)
{
    if (role == ProjectSession::TrackRole::fx) return style::ChannelRole::fxReturn;
    // A bus (and so a bus folder) keeps a neutral strip like a track; its colour only tints the name box.
    return style::ChannelRole::track;
}

using channelText::dbText;
using channelText::panText;
using channelText::widthText;

// Destination and mute state only: the row carries its own level knob and placement control.
juce::String sendName(const ProjectSession::SendInfo& send)
{
    const auto destination = send.resolved ? send.destination : "Unresolved bus " + juce::String(send.bus + 1);
    return destination + (send.enabled ? juce::String() : " (muted)");
}

juce::String sendSignature(const ProjectSession::SendInfo& send)
{
    return send.resolved ? send.destination : "?" + juce::String(send.bus);
}

float meterFraction(double db) { return ProjectSession::MeterBallistics::fraction(db); }

const std::optional<ProjectSession::SendInfo> findSend(const std::vector<ProjectSession::SendInfo>& sends, int bus)
{
    for (const auto& send : sends)
        if (send.bus == bus) return send;
    return {};
}
}

//==============================================================================
float ChannelStrip::faderFraction(juce::Slider& fader, float meterFraction)
{
    // MeterBallistics fractions are linear over -60..+6 dB; silence stays at the bottom.
    return meterFraction <= 0.0f ? 0.0f : faderFractionForDb(fader, meterFraction * 66.0 - 60.0);
}

//==============================================================================
ChannelStrip::WidthKnob::WidthKnob()
{
    setRange(ProjectSession::minimumWidth, ProjectSession::maximumWidth, 0.01);
    setDoubleClickReturnValue(true, 1.0);
    setTitle("Stereo width");
    setDescription("Mid/side width for the selected channel: 0% mono, 100% unchanged stereo, 200% max width. "
                   "Double-click resets to 100%. Drag is one undo step.");
    setTooltip(getDescription());
}

void ChannelStrip::showAutomationMenu(const juce::String& key, juce::Component& anchor)
{
    if (!target.isValid() || key.isEmpty()) return;
    automationMenu::show(session, target, key, anchor, [this] { notifyChanged(); },
                         [this](const juce::Result& r) { if (onResult) onResult(r); }, commandShortcut);
}

//==============================================================================
ChannelStrip::ChannelStrip(ProjectSession& s) : session(s)
{
    setTitle("Channel strip");
    setDescription("Complete channel strip for the selected channel: input, trim, plugin, insert effects, "
                   "sends, output, pan, fader, level meter, mute and solo.");
    setWantsKeyboardFocus(false);
    nameLabel.setFont(style::font(style::metrics::heading).boldened());
    // A long channel name truncates with an ellipsis instead of shrinking the type.
    nameLabel.setMinimumHorizontalScale(1.0f);
    emptyLabel.setFont(style::font(style::metrics::body));
    emptyLabel.setColour(juce::Label::textColourId, palette::secondary);
    emptyLabel.setJustificationType(juce::Justification::centredTop);
    emptyLabel.setText("No channel selected\n\nSelect a channel in the arrangement to inspect its strip.\n"
                       "Use Actions > Toggle channel strip inspector to hide or show it.",
                       juce::dontSendNotification);
    for (auto* label : { &trimValue, &panValue, &widthValue, &faderValue })
        style::configureChannelValue(*label, label == &faderValue);
    nameLabel.setTitle("Channel name");
    iconView.setTitle("Track icon");
    iconView.onOpen = [this] { if (onTrackIcon && target.isValid()) onTrackIcon(target, iconView.getScreenBounds()); };
    emptyLabel.setTitle("Channel strip empty state");
    trimValue.setTitle("Input trim value");
    panValue.setTitle("Pan value");
    widthValue.setTitle("Stereo width value");
    faderValue.setTitle("Fader value");

    nameBox.setTitle("Channel name box");
    nameBox.setBorderSize({ 0, 4, 2, 4 });

    // Trim and pan are knobs so the linear fader owns the only long throw on the strip.
    trimKnob.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    trimKnob.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    trimKnob.setRange(ProjectSession::trimMinimumDb, ProjectSession::trimMaximumDb, 0.1);
    trimKnob.setDoubleClickReturnValue(true, 0.0);
    trimKnob.setTitle("Input trim");
    trimKnob.setDescription("Audio gain stage before the instrument and the insert effects, -24 to +24 dB. "
                            "Double-click resets to 0 dB. Drag is one undo step.");
    trimKnob.onDragStart = [this] { if (target.isValid()) session.beginChannelGesture("Input trim"); };
    trimKnob.onDragEnd = [this] { session.endChannelGesture(); notifyChanged(); };
    trimKnob.onValueChange = [this] { applyTrim(); };

    panKnob.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    panKnob.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    panKnob.setRange(-1.0, 1.0, 0.01);
    panKnob.setDoubleClickReturnValue(true, 0.0);
    panKnob.setTitle("Pan");
    panKnob.setDescription("Tracktion pan for the selected channel. Double-click centres. Drag is one undo step.");
    panKnob.onDragStart = [this] { if (target.isValid()) session.beginChannelGesture("Channel pan"); };
    panKnob.onDragEnd = [this] { session.endChannelGesture(); notifyChanged(); };
    panKnob.onValueChange = [this] { applyPan(); };

    // Pan and width are the two halves of the stereo image: L/R and mid/side.
    widthKnob.onDragStart = [this] { if (target.isValid()) session.beginChannelGesture("Stereo width"); };
    widthKnob.onDragEnd = [this] { session.endChannelGesture(); notifyChanged(); };
    widthKnob.onValueChange = [this] { applyWidth(); };

    faderSlider.setSliderStyle(juce::Slider::LinearVertical);
    faderSlider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    // Tracktion's volume tops out at +6 dB, so the fader's range is the engine's.
    faderSlider.setRange(ProjectSession::faderMinimumDb, ProjectSession::faderMaximumDb, 0.1);
    faderSlider.setSkewFactorFromMidPoint(-18.0);
    faderSlider.setDoubleClickReturnValue(true, 0.0);
    faderSlider.setTitle("Fader");
    faderSlider.setDescription("Tracktion channel fader in dB with a long throw; the level meter is post-fader "
                               "and carries the dB scale. Double-click resets to 0 dB. Drag is one undo step.");
    faderSlider.onDragStart = [this] { if (target.isValid()) session.beginChannelGesture("Channel fader"); };
    faderSlider.onDragEnd = [this] { session.endChannelGesture(); notifyChanged(); };
    faderSlider.onValueChange = [this] { applyFader(); };
    panKnob.onAutomationMenu = [this] { showAutomationMenu("channel/pan", panKnob); };
    widthKnob.onAutomationMenu = [this] { showAutomationMenu("channel/width", widthKnob); };
    faderSlider.onAutomationMenu = [this] { showAutomationMenu("channel/volume", faderSlider); };

    muteButton.setTitle("Mute");
    muteButton.setDescription("Mute the selected channel.");
    muteButton.onClick = [this]
    {
        if (!target.isValid()) return;
        if (onResult) onResult(session.setTrackState({ target }, false, muteButton.getToggleState()));
        notifyChanged();
    };
    soloButton.setTitle("Solo");
    soloButton.setDescription("Solo the selected channel; solo is additive.");
    soloButton.onClick = [this]
    {
        if (!target.isValid()) return;
        if (onResult) onResult(session.setTrackState({ target }, true, soloButton.getToggleState()));
        notifyChanged();
    };
    outputButton.setTitle("Output destination");
    // D109: while the second strip shows a send, a click returns it to the output.
    outputButton.onClick = [this]
    {
        if (onShowSend && shownDestination && shownDestination() >= 0) { onShowSend(-1); triggerAsyncUpdate(); }
        else if (onOutputMenu) onOutputMenu();
    };
    outputButton.onMenu = [this] { if (onOutputMenu) onOutputMenu(); };
    menuAnchor::mark(outputButton, "output");
    // D29: the master's mono listen is a strip control as well as an Actions command.
    monoButton.setTitle("Mono listening");
    monoButton.setDescription("Listen to the master in mono. The fold is applied after the master fader "
                              "and the meter shows the folded signal. Saved with the document and undoable.");
    monoButton.setTooltip(monoButton.getDescription());
    monoButton.setClickingTogglesState(false);
    monoButton.onClick = [this]
    {
        if (!target.isValid()) return;
        if (onResult) onResult(session.setMasterMono(!session.masterMono()));
        notifyChanged();
    };

    // Record and monitor are the same affordances as the arrangement header, icons included.
    armButton.setTitle("Arm");
    armButton.setDescription("Arm this channel as the recording target; the track header shows the same state.");
    armButton.setClickingTogglesState(false);
    armButton.onClick = [this]
    {
        if (!target.isValid() || session.isRecording()) return;
        if (onResult) onResult(session.toggleRecordArm(target));
        notifyChanged();
    };
    monitorButton.setTitle("Monitor");
    monitorButton.setDescription("Monitor the selected MIDI input on this channel; the track header shows the same state.");
    monitorButton.setClickingTogglesState(false);
    monitorButton.onClick = [this]
    {
        if (!target.isValid() || session.isRecording()) return;
        // D100: an audio track's monitor is its audio input monitoring, through the registry (feedback warning).
        if (trackKind::isAudio(target)) { if (onTrackCommand) onTrackCommand(command::trackAudioMonitor, target); }
        else session.cycleMonitorMode(target);
        notifyChanged();
    };
    freezeButton.setTitle("Freeze");
    freezeButton.setWantsKeyboardFocus(false);
    freezeButton.onClick = [this]
    {
        if (target.isValid() && onTrackCommand) onTrackCommand(command::toggleFreeze, target);
        notifyChanged();
    };

    for (auto* component : std::initializer_list<juce::Component*> {
            &nameLabel, &emptyLabel, &trimKnob, &panKnob, &widthKnob, &faderSlider,
            &trimValue, &panValue, &widthValue, &faderValue, &muteButton, &soloButton, &monoButton, &outputButton,
            &armButton, &monitorButton, &freezeButton, &timeOffset, &chainLatency, &pdcWait, &modeChip, &nameBox, &eqCurve })
    {
        addAndMakeVisible(component);
        makePointerOnly(*component);
    }

    timeOffset.setSliderStyle(juce::Slider::IncDecButtons);
    timeOffset.setTextBoxStyle(juce::Slider::TextBoxLeft, false, 72, 24);
    timeOffset.setRange(-1000, 1000, 0.01);
    timeOffset.setTextValueSuffix(" ms");
    timeOffset.setTitle("Track time offset");
    timeOffset.setTooltip("Negative plays earlier, positive later. Musical positions stay fixed. Double-click or Option-click resets to zero.");
    timeOffset.setDoubleClickReturnValue(true, 0, juce::ModifierKeys::altModifier);
    makePointerOnly(timeOffset);
    for (auto* child : timeOffset.getChildren())
    {
        child->setTitle("Track time offset " + child->getName());
        makePointerOnly(*child);
    }
    timeOffset.onValueChange = [this]
    {
        if (!target.isValid()) return;
        const auto result = session.setTrackTimeOffsetMs(target, timeOffset.getValue());
        if (onResult) onResult(result);
        if (result.failed()) timeOffset.setValue(session.trackTimeOffsetMs(target), juce::dontSendNotification);
        notifyChanged();
    };
    for (auto* component : std::initializer_list<juce::Component*> {&timeOffset, &chainLatency, &pdcWait})
    {
        addAndMakeVisible(component);
        makePointerOnly(*component);
    }
    chainLatency.setTitle("Plugin chain latency"); pdcWait.setTitle("Maximum PDC balancing wait");
    for (auto* label : {&chainLatency, &pdcWait}) label->setFont(style::font(style::metrics::small));
    rebuild();
    startTimerHz(25);
}

ChannelStrip::~ChannelStrip() { stopTimer(); }

void ChannelStrip::makePointerOnly(juce::Component& component)
{
    component.setWantsKeyboardFocus(false);
    component.setMouseClickGrabsKeyboardFocus(false);
}

void ChannelStrip::paint(juce::Graphics& g)
{
    const auto role = target.isValid() ? session.role(target) : ProjectSession::TrackRole::hybrid;
    // The surface stays neutral; a track colour never washes it.
    style::paintChannelBackground(g, getLocalBounds(), paintRole(role), juce::Colours::transparentBlack, false);
    for (const auto& [title, y] : headingRows)
        if (title == "Track") style::paintSectionHeading(g, { gutter, y, getWidth() - gutter * 2, headingHeight - 4 }, title);
    if (!columnOnly() && columnGapWidth > 0)
    {
        g.setColour(palette::background);
        g.fillRect(chainWidth(), columnTop, columnGapWidth, getHeight() - columnTop);
    }
    if (empty) return;
    {
        const auto colour = channelColour(session, target);
        const auto role2 = session.role(target);
        const auto tint = colour.value_or(!trackRole::usesTrackColour(role2) ? roleColour(role2) : palette::divider);
        style::paintChannelName(g, style::controlBody(nameBox.getBounds()).toFloat(), tint);
    }
    if (!meterArea.isEmpty())
    {
        const auto onFader = [this](float fraction) { return faderFraction(faderSlider, fraction); };
        style::paintStereoMeter(g, meterArea,
            { onFader(ballistics.peakL), onFader(ballistics.holdL), clipTicks > 0 },
            { onFader(ballistics.peakR), onFader(ballistics.holdR), clipTicks > 0 });
        paintMeterScale(g, meterArea, true, [this](double db) { return faderFractionForDb(faderSlider, db); });
        style::paintGainReduction(g, reductionArea, reduction);
    }
}

// dB ticks turn the meter into a readable instrument instead of a decorated bar.
void ChannelStrip::paintMeterScale(juce::Graphics& g, juce::Rectangle<int> meter, bool labelsLeft,
                                   const std::function<float(double)>& fractionFor)
{
    // 0 dB first, so a short meter always keeps the unity label.
    static constexpr double ticks[] { 0.0, 6.0, -6.0, -12.0, -24.0, -36.0, -48.0 };
    g.setFont(style::font(style::metrics::small));
    std::vector<int> labels;
    for (const auto db : ticks)
    {
        const auto fraction = static_cast<double>(fractionFor ? fractionFor(db) : meterFraction(db));
        const auto y = meter.getY() + juce::roundToInt((1.0 - fraction) * static_cast<double>(meter.getHeight()));
        const int tick = db == 0.0 ? 6 : 4;
        g.setColour(db == 0.0 ? palette::secondary : palette::divider);
        g.fillRect(labelsLeft ? meter.getX() - 2 - tick : meter.getRight() + 4, y, tick, 1);
        // A short meter keeps every tick but only the labels that do not collide.
        if (std::any_of(labels.begin(), labels.end(), [y](int other) { return std::abs(y - other) < 12; })) continue;
        labels.push_back(y);
        g.setColour(palette::secondary);
        if (labelsLeft)
            g.drawText(juce::String(static_cast<int>(db)), meter.getX() - 40, y - 6, 30, 12, juce::Justification::centredRight, false);
        else
            g.drawText(juce::String(static_cast<int>(db)), meter.getRight() + 12, y - 6, 30, 12,
                       juce::Justification::centredLeft, false);
    }
}

void ChannelStrip::resized()
{
    layoutContent();
}

void ChannelStrip::showEmptyState(bool shouldBeEmpty)
{
    empty = shouldBeEmpty;
    for (auto* component : std::initializer_list<juce::Component*> {
            &nameLabel, &trimKnob, &panKnob, &widthKnob, &faderSlider,
            &trimValue, &panValue, &widthValue, &faderValue, &muteButton, &soloButton, &monoButton, &outputButton,
            &armButton, &monitorButton, &freezeButton, &timeOffset, &chainLatency, &pdcWait, &modeChip, &nameBox, &eqCurve })
        component->setVisible(!empty);
    if (empty) iconView.setVisible(false);
    emptyLabel.setVisible(empty && !channelSource); // D109: the second strip stays blank
}

juce::TextButton& ChannelStrip::addButton(const juce::String& text, const juce::String& description,
                                          std::function<void()> action)
{
    auto button = std::make_unique<juce::TextButton>(text);
    auto& row = *button;
    row.setTitle(text);
    row.setDescription(description);
    row.setTooltip(description);
    row.onClick = std::move(action);
    makePointerOnly(row);
    addAndMakeVisible(row);
    owned.push_back(std::move(button));
    return row;
}

void ChannelStrip::pushPluginLatency(int slot)
{
    const auto seconds = session.pluginLatencySeconds(target, slot);
    if (seconds <= 0) return; // D109: the narrow column names only a delay that exists
    auto label = std::make_unique<juce::Label>();
    const auto rate = session.trackLatency(target).sampleRate;
    label->setTitle(slot < 0 ? "Instrument declared latency" : "Insert declared latency " + juce::String(slot + 1));
    const auto full = "Latency: " + (rate > 0 ? juce::String(juce::roundToInt(seconds * rate)) + " smp / " : juce::String())
        + juce::String(seconds * 1000, 2) + " ms";
    label->setText(rate > 0 ? juce::String(juce::roundToInt(seconds * rate)) + " smp" : juce::String(seconds * 1000, 1) + " ms",
                   juce::dontSendNotification);
    label->setFont(style::font(style::metrics::small));
    label->setColour(juce::Label::textColourId, palette::secondary);
    label->setTooltip(full + ". Plugin-declared processing delay, not CPU usage. Only you decide whether to bypass it.");
    addAndMakeVisible(*label);
    makePointerOnly(*label);
    pushControl(*label, 14, 3);
    owned.push_back(std::move(label));
}

void ChannelStrip::styleSlot(juce::TextButton& button, bool active, bool muted)
{
    const auto fill = active ? palette::content : palette::field;
    button.setColour(juce::TextButton::buttonColourId, fill);
    button.setColour(juce::TextButton::textColourOffId,
                     muted ? palette::disabled : active ? foregroundOn(fill) : palette::text);
}

automationMenu::WithMenu<juce::Slider>& ChannelStrip::addKnob(const juce::String& name, const juce::String& description, double minimum,
                                    double maximum, double value, std::function<void(double)> action)
{
    auto knob = std::make_unique<automationMenu::WithMenu<juce::Slider>>(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox);
    auto& row = *knob;
    row.setTitle(name);
    row.setDescription(description);
    row.setTooltip(description);
    row.setRange(minimum, maximum, 0.1);
    row.setValue(value, juce::dontSendNotification);
    row.setDoubleClickReturnValue(true, juce::jlimit(minimum, maximum, 0.0));
    row.onDragStart = [this, live = &row] { if (target.isValid()) session.beginChannelGesture(live->getTitle()); };
    row.onDragEnd = [this] { session.endChannelGesture(); notifyChanged(); };
    row.onValueChange = [callback = std::move(action), live = &row] { if (callback) callback(live->getValue()); };
    makePointerOnly(row);
    addAndMakeVisible(row);
    owned.push_back(std::move(knob));
    return row;
}

void ChannelStrip::pushHeading(const juce::String& title)
{
    Block block;
    block.kind = BlockKind::heading;
    block.heading = title;
    block.gapAfter = 0;
    blocks.push_back(std::move(block));
}

void ChannelStrip::pushControl(juce::Component& component, int height, int gapAfter)
{
    pushRow({ { &component, 0 } }, height, gapAfter);
}

void ChannelStrip::pushRow(std::initializer_list<Column> columns, int height, int gapAfter, bool centred)
{
    Block block;
    size_t index = 0;
    for (const auto& column : columns)
    {
        if (column.component == nullptr || index >= block.columns.size()) continue;
        // UI10: a label's default inner border would push its text right of the headings and fields.
        if (auto* label = dynamic_cast<juce::Label*>(column.component)) label->setBorderSize({});
        addAndMakeVisible(*column.component);
        block.columns[index++] = column;
    }
    block.height = height;
    block.gapAfter = gapAfter;
    block.centred = centred;
    blocks.push_back(std::move(block));
}

ChannelStrip::Sections ChannelStrip::measureSections() const
{
    Sections heights {};
    size_t section = 0;
    for (const auto& block : blocks)
    {
        if (block.kind == BlockKind::heading)
        {
            section = sectionOf(block.heading);
            heights[section] += headingSize(section);
        }
        else heights[section] += block.kind == BlockKind::fader ? faderMinimumHeight + 20 + block.gapAfter
                                                                : block.height + block.gapAfter;
    }
    return heights;
}

void ChannelStrip::alignSections(const Sections& minimums, int columnHeight)
{
    minimum = minimums;
    columnTarget = columnHeight;
    layoutContent();
    repaint();
}

void ChannelStrip::layoutContent()
{
    headingRows.clear();
    // D109: in a taller panel the columns grow to the host's target, through the fader, and stay on the bottom
    // edge; the rest of the spare height opens between the header and them.
    natural = measureSections();
    Sections aligned {};
    int naturalHeight = 6;
    for (size_t i = 0; i < aligned.size(); ++i)
    {
        aligned[i] = std::max(natural[i], minimum[i]);
        naturalHeight += aligned[i];
    }
    headerRows = aligned[0] + aligned[1];
    const int spare = juce::jmax(0, getHeight() - 8 - naturalHeight);
    int columns = 0;
    for (size_t i = 2; i < aligned.size(); ++i) columns += aligned[i];
    const int stretch = juce::jlimit(0, spare, columnTarget - columns);
    columnTop = headerRows + spare - stretch;

    // D109: each heading starts at its section's aligned top; sections 0 and 1 are the header.
    const auto sectionTop = [&](size_t index)
    {
        int top = 6 + (index >= 2 ? spare - stretch : 0);
        for (size_t i = 0; i < index; ++i) top += aligned[i] + (i == 7 ? stretch : 0);
        return top;
    };
    int y = 6;
    size_t section = 0;
    for (const auto& block : blocks)
    {
        const bool header = section < 2;
        const int left = header ? gutter : columnGutter;
        const int width = juce::jmax(40, (header ? getWidth() : chainWidth()) - left * 2);
        if (block.kind == BlockKind::heading)
        {
            section = sectionOf(block.heading);
            y = sectionTop(section);
            headingRows.emplace_back(block.heading, y);
            y += headingSize(section);
            continue;
        }
        if (block.kind == BlockKind::fader)
        {
            const int faderHeight = faderMinimumHeight + stretch;
            const auto& fader = block.columns[0];
            const auto& value = block.columns[1];
            if (fader.component != nullptr) fader.component->setBounds(left, y, style::faderWidth, faderHeight);
            if (auto* label = dynamic_cast<juce::Label*>(value.component)) label->setBorderSize({});
            if (value.component != nullptr) value.component->setBounds(left, y + faderHeight + 2, width, 16);
            // The meter spans exactly the fader's travel (inside the cap's inset), so one scale reads both.
            const int inset = getLookAndFeel().getSliderThumbRadius(faderSlider);
            // D140: the gain-reduction column sits right of the meter, always there.
            const int travel = juce::jmax(0, faderHeight - inset * 2);
            reductionArea = { left + width - style::reductionWidth, y + inset, style::reductionWidth, travel };
            meterArea = { reductionArea.getX() - style::reductionGap - style::meterWidth, y + inset, style::meterWidth, travel };
            y += faderHeight + 20 + block.gapAfter;
            continue;
        }
        int fixed = 0, fills = 0, present = 0;
        for (const auto& column : block.columns)
        {
            if (column.component == nullptr) continue;
            ++present;
            if (column.width > 0) fixed += column.width; else ++fills;
        }
        if (block.bleed && block.columns[0].component != nullptr)
        {
            block.columns[0].component->setBounds(0, y, header ? getWidth() : chainWidth(), block.height);
            y += block.height + block.gapAfter;
            continue;
        }
        const int remaining = juce::jmax(0, width - fixed - columnGap * juce::jmax(0, present - 1));
        const int share = fills > 0 ? remaining / fills : 0;
        int x = left;
        if (block.centred) x += remaining / 2;
        for (const auto& column : block.columns)
        {
            if (column.component == nullptr) continue;
            const int columnWidth = column.width > 0 ? column.width : share;
            column.component->setBounds(x, y, columnWidth, block.height);
            x += columnWidth + columnGap;
        }
        y += block.height + block.gapAfter;
    }
    contentHeight = naturalHeight + 8;
    emptyLabel.setBounds(gutter, 24, juce::jmax(60, getWidth() - gutter * 2), 200);
}

namespace
{
// D81: the freeze point, a separator in the insert list: everything above it is in the frozen file. Dragged like a
// slot while the track is live (dashed line); fixed while it is frozen (solid line).
struct FreezePointRow final : juce::Component, juce::SettableTooltipClient
{
    bool frozen = false;
    std::function<int(int)> slotsAbove;     // the inserts above a y of the strip
    std::function<void(int)> onPreview, onMoved;
    void paint(juce::Graphics& g) override
    {
        auto area = getLocalBounds();
        g.setColour(palette::accent);
        style::drawIcon(g, style::Icon::freeze, area.removeFromLeft(11).toFloat().withSizeKeepingCentre(11.0f, 11.0f), palette::accent);
        area.removeFromLeft(5);
        g.setFont(style::font(style::metrics::small).boldened());
        const auto text = juce::String("FREEZE POINT");
        const auto width = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), text) + 6;
        g.drawText(text, area.removeFromLeft(width), juce::Justification::centredLeft, false);
        if (area.getWidth() < 8) return; // a strip too narrow for the line shows the words alone
        const auto y = static_cast<float>(getHeight() / 2);
        juce::Path line;
        line.startNewSubPath(static_cast<float>(area.getX()), y);
        line.lineTo(static_cast<float>(area.getRight()), y);
        if (frozen) g.strokePath(line, juce::PathStrokeType(1.0f));
        else
        {
            juce::Path dashed;
            const float dashes[] { 3.0f, 3.0f };
            juce::PathStrokeType(1.0f).createDashedStroke(dashed, line, dashes, 2);
            g.fillPath(dashed);
        }
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (frozen || !e.mouseWasDraggedSinceMouseDown()) return;
        dragged = true;
        if (onPreview) onPreview(target(e));
    }
    void mouseUp(const juce::MouseEvent& e) override
    {
        if (onPreview) onPreview(-1);
        if (std::exchange(dragged, false) && onMoved) onMoved(target(e));
    }
    int target(const juce::MouseEvent& e) const
    { return slotsAbove ? slotsAbove(e.getEventRelativeTo(getParentComponent()).y) : 0; }
    bool dragged = false;
};
}
void ChannelStrip::pushFreezePoint(bool frozen)
{
    auto row = std::make_unique<FreezePointRow>();
    auto& point = *row;
    point.frozen = frozen;
    point.setTitle("Freeze point");
    point.setTooltip(frozen ? juce::String(ProjectSession::frozenMessage)
                            : juce::String("Freeze point: the plugins above it are in the frozen file. Drag it between the inserts."));
    point.setMouseCursor(frozen ? juce::MouseCursor::NormalCursor : juce::MouseCursor::DraggingHandCursor);
    point.slotsAbove = [this](int y)
    {
        int above = 0;
        for (auto* slot : freezeSlots) if (slot->getBounds().getCentreY() < y) ++above;
        return above;
    };
    point.onPreview = [this](int place) { if (freezePreview != place) { freezePreview = place; repaint(); } };
    point.onMoved = [this](int place)
    {
        const auto result = session.setFreezePoint(target, place);
        if (onResult) onResult(result);
        if (onChanged) onChanged();
        triggerAsyncUpdate();
    };
    addAndMakeVisible(point);
    owned.push_back(std::move(row));
    pushControl(point, 16, 4);
}
void ChannelStrip::paintOverChildren(juce::Graphics& g)
{
    if (marked != nullptr)
    {
        g.setColour(style::colours::accent.withAlpha(0.85f));
        g.drawRoundedRectangle(style::controlBody(marked->getBounds()).toFloat().reduced(0.75f), style::metrics::controlRadius, 1.5f);
    }
    if (freezePreview < 0 || freezeSlots.empty()) return;
    const auto count = static_cast<int>(freezeSlots.size());
    const auto* slot = freezeSlots[static_cast<size_t>(std::min(freezePreview, count - 1))];
    const int y = freezePreview < count ? slot->getY() - 3 : slot->getBottom() + 1;
    g.setColour(palette::accent);
    g.fillRect(slot->getX(), y, chainWidth() - slot->getX() * 2, 2);
}
void ChannelStrip::rebuild()
{
    if (gestureActive()) return;
    marked = nullptr;
    liveSends.clear();
    owned.clear();
    blocks.clear();
    headingRows.clear();
    target = currentChannel();
    renderedSignature = modelSignature();
    renderedName = target.isValid() ? session.trackName(target) : juce::String();
    showEmptyState(!target.isValid());
    if (!target.isValid())
    {
        const auto previous = natural;
        layoutContent();
        repaint();
        if (natural != previous && onLayoutChanged) onLayoutChanged();
        return;
    }

    const auto role = session.role(target);
    const bool hybrid = trackRole::acceptsClips(role);
    // D29: the master ends the mix. The summed channels arrive already trimmed and panned, so the
    // master has no input section, no input trim and no stereo-width stage; it keeps ordinary pan.
    const bool master = role == ProjectSession::TrackRole::master;
    const bool recording = session.recordingOn(target);
    const bool armed = session.recordArmed(target);
    const auto link = session.trackLink(target); // D151: it only sends MIDI, so nothing of the audio path is shown
    if (link)
    {
        for (auto* component : std::initializer_list<juce::Component*> { &trimKnob, &trimValue, &eqCurve, &modeChip, &panKnob, &panValue, &widthKnob, &widthValue,
                                                                         &faderSlider, &faderValue, &outputButton, &chainLatency, &pdcWait })
            component->setVisible(false);
        meterArea = reductionArea = {};
        freezeSlots.clear();
        freezePreview = -1;
    }

    nameBox.setText(renderedName, juce::dontSendNotification);
    nameBox.setTooltip(renderedName);
    // D109: the header belongs to the selected channel; the second column has none.
    if (columnOnly())
        for (auto* component : std::initializer_list<juce::Component*> { &nameLabel, &armButton, &monitorButton, &freezeButton, &timeOffset, &chainLatency, &pdcWait })
            component->setVisible(false);
    else
    {
        // ---- Identity: name and, for hybrid channels, the record/monitor pair on one line -------
        nameLabel.setText(renderedName, juce::dontSendNotification);
        nameLabel.setTooltip(renderedName);
        if (hybrid)
        {
            armButton.setVisible(true);
            monitorButton.setVisible(true);
            armButton.setCapturing(recording);
            armButton.setToggleState(armed || recording, juce::dontSendNotification);
            armButton.setEnabled(!session.isRecording());
            armButton.repaint();
            if (trackKind::isAudio(target))
            {
                monitorButton.setToggleState(session.audioMonitoring(target), juce::dontSendNotification);
                monitorButton.setMonitorMark(style::TrackStateButton::MonitorMark::manual);
                monitorButton.setTooltip("Audio Monitoring: " + juce::String(session.audioMonitoring(target) ? "On" : "Off"));
            }
            else monitorButton.setTooltip(showMonitorState(monitorButton, session, target));
            monitorButton.setEnabled(!session.isRecording());
            const bool frozen = session.trackFrozen(target);
            const bool stale = frozen && session.freezeStale(target);
            const auto refusal = frozen ? juce::String() : session.freezeRefusal(target);
            freezeButton.setVisible(true);
            freezeButton.setToggleState(frozen, juce::dontSendNotification);
            freezeButton.setStale(stale);
            freezeButton.setEnabled(frozen || refusal.isEmpty());
            freezeButton.setTooltip(stale ? "Freeze is out of date" : frozen ? "Unfreeze track" : refusal.isEmpty() ? "Freeze track" : refusal);
            const auto* icon = trackIcons::shown(session.applicationSettings(), trackIcons::channelStrip) ? style::trackIcon::find(trackIcons::read(target)) : nullptr;
            iconView.icon = icon != nullptr ? icon->id : juce::String();
            iconView.setTooltip(icon != nullptr ? icon->name + ". Double-click to choose another icon" : juce::String());
            iconView.setVisible(icon != nullptr);
            if (icon != nullptr)
                pushRow({ { &iconView, 20 }, { &nameLabel, 0 }, { &armButton, iconSize }, { &monitorButton, iconSize }, { &freezeButton, iconSize } }, 24, 4);
            else pushRow({ { &nameLabel, 0 }, { &armButton, iconSize }, { &monitorButton, iconSize }, { &freezeButton, iconSize } }, 24, 4);
        }
        else
        {
            armButton.setVisible(false);
            monitorButton.setVisible(false);
            freezeButton.setVisible(false);
            iconView.setVisible(false);
            pushControl(nameLabel, 24, 4);
        }

        // ---- UI10.4: the TRACK block. What is not signal path (record mode, timing, lanes) sits under
        // the name, before the chain; the chain then reads Input → … → Output as on a mixer strip.
        const auto caption = [this](const juce::String& text)
        {
            auto label = std::make_unique<juce::Label>();
            label->setText(text, juce::dontSendNotification);
            label->setTitle(text);
            label->setFont(style::font(style::metrics::small));
            label->setColour(juce::Label::textColourId, palette::secondary);
            makePointerOnly(*label);
            addAndMakeVisible(*label);
            auto& shown = *label;
            owned.push_back(std::move(label));
            return &shown;
        };
        pushHeading("Track");
        if (trackKind::isMidi(target) || trackKind::isAudio(target))
        {
            // D66: the track's record mode (D76: audio tracks too) (UI10.4: in the Track block); Global shows the global word.
            const auto own = session.trackRecordMode(target);
            const auto mode = own.value_or(session.recordMode());
            auto& record = addButton((own ? takes::name(mode) : "Global (" + takes::name(mode) + ")") + juce::String::fromUTF8(" \xe2\x96\xbe"),
                                     "Record mode of this track: Global follows the transport's", {});
            record.onClick = [this, &record] { if (onRecordModeMenu) onRecordModeMenu(target, record); };
            record.setTitle("Record mode: " + record.getButtonText());
            record.setColour(juce::TextButton::textColourOffId, !own ? palette::secondary : mode == takes::Mode::replace ? palette::danger
                                                                : mode == takes::Mode::newTake ? palette::accent : palette::secondary);
            auto label = std::make_unique<juce::Label>();
            label->setText("Record", juce::dontSendNotification);
            label->setTitle("Record");
            label->setFont(style::font(style::metrics::small));
            label->setColour(juce::Label::textColourId, palette::secondary);
            makePointerOnly(*label);
            addAndMakeVisible(*label);
            auto* recordCaption = label.get();
            owned.push_back(std::move(label));
            pushRow({ { recordCaption, captionColumn }, { &record, 0 } }, 24, own && *own != session.recordMode() ? 2 : 4);
            if (own && *own != session.recordMode())
            {
                auto note = std::make_unique<juce::Label>();
                note->setText("Overrides global " + takes::name(session.recordMode()), juce::dontSendNotification);
                note->setTitle(note->getText());
                note->setFont(style::font(style::metrics::small));
                note->setColour(juce::Label::textColourId, palette::secondary);
                makePointerOnly(*note);
                addAndMakeVisible(*note);
                auto& shown = *note;
                owned.push_back(std::move(note));
                pushControl(shown, 14, 4);
            }
            // D78: Follow global transposition, the track menu's entry as a checkbox (registry command, ticked = follows).
            auto follow = std::make_unique<juce::ToggleButton>("Follow");
            follow->setTitle("Follow global transposition");
            follow->setTooltip(withShortcut("Follow global transposition: off plays this track as written",
                                            commandShortcut ? commandShortcut(command::toggleFollowTransposition) : juce::String()));
            follow->setToggleState(session.ownFollowsTransposition(target), juce::dontSendNotification);
            follow->setEnabled(!session.isRecording());
            follow->setWantsKeyboardFocus(false);
            follow->onClick = [this] { if (onTrackCommand) onTrackCommand(command::toggleFollowTransposition, target); };
            addAndMakeVisible(*follow);
            auto& followShown = *follow;
            owned.push_back(std::move(follow));
            pushRow({ { caption("Transpose"), captionColumn }, { &followShown, 0 } }, 20, 4);
        }
        const auto latency = session.trackLatency(target);
        const auto text = [&](int samples)
        {
            return juce::String(samples) + " smp / " + juce::String(samples * 1000.0 / latency.sampleRate, 2) + " ms";
        };
        timeOffset.setValue(session.trackTimeOffsetMs(target), juce::dontSendNotification);
        timeOffset.setEnabled(!session.isRecording());
        // The track delay carries its caption like Record and Lanes, so the field never reads as bare numbers.
        pushRow({ { caption("Delay"), captionColumn }, { &timeOffset, 0 } }, 24, 4);
        chainLatency.setText("Chain: " + (latency.sampleRate > 0 ? text(latency.chainSamples) : juce::String("Unavailable")), juce::dontSendNotification);
        pdcWait.setText("PDC wait: " + (latency.pdcWaitSamples >= 0 && latency.sampleRate > 0 ? text(latency.pdcWaitSamples) : juce::String("No playback graph")), juce::dontSendNotification);
        pdcWait.setTooltip("Largest actual balancing delay across this channel's output paths. Downstream plugin processing is separate.");
        if (!link) { pushControl(chainLatency, 18, 0); pushControl(pdcWait, 18, 4); }
        {
            juce::StringArray names;
            for (const auto& item : session.automationTargets(target))
                if (item.automated) names.add(item.name);
            auto* lanes = caption(names.isEmpty() ? juce::String("none") : "A " + juce::String(names.size()) + juce::String::fromUTF8(" \xc2\xb7 ") + names.joinIntoString(", "));
            lanes->setColour(juce::Label::textColourId, palette::text);
            lanes->setTooltip("Parameters with a curve on this channel");
            lanes->setTitle("Automation lanes: " + lanes->getText());
            pushRow({ { caption("Lanes"), captionColumn }, { lanes, 0 } }, 18, 6);
        }
    }

    // ---- Input: a master sums channels instead of taking an input ------------------------
    if (!master)
    {
        pushHeading("Input");
        if (hybrid && trackKind::isAudio(target))
        {
            // D100: an audio track has one input, the physical audio input.
            auto& audio = addButton("Audio: " + session.audioInputName(target),
                                    "Choose the physical audio input for this audio track", [this] { if (onInputMenu) onInputMenu(); });
            menuAnchor::mark(audio, "input");
            pushControl(audio, 24, 4);
            // D123: the ARA slot, between the input and the trim: ARA acts on the parts, before the channel's chain.
            const auto ara = session.trackAra(target);
            auto araSlot = std::make_unique<style::SlotButton>(ara.id.isEmpty() ? juce::String("+") : ara.name);
            auto& slot = *araSlot;
            const bool held = ara.problem.isNotEmpty();
            slot.setTitle(ara.id.isEmpty() ? juce::String("ARA slot: empty") : "ARA slot: " + ara.name);
            slot.setTooltip(ara.id.isEmpty() ? juce::String("ARA plugin for the whole track. Click to choose one")
                            : held ? ara.name + " " + ara.problem + ". Its parts play their original audio; their edits are kept. Right-click for the slot menu"
                            : ara.name + " edits every part of this track. Click to open it; right-click to change, render or remove it");
            slot.onClick = [this, empty = ara.id.isEmpty()]
            {
                // An empty slot opens the picker; a loaded one opens the plugin's editor.
                if (empty) { if (onAraMenu) onAraMenu(); }
                else if (onAraSlot) onAraSlot();
            };
            slot.onMenu = [this] { if (onAraMenu) onAraMenu(); };
            makePointerOnly(slot);
            menuAnchor::mark(slot, "ara");
            addAndMakeVisible(slot);
            owned.push_back(std::move(araSlot));
            styleSlot(slot, ara.id.isNotEmpty() && !held);
            style::setQuarantineMark(slot, held);
            style::setAraTag(slot, ara.id.isEmpty() ? style::AraTag::empty : style::AraTag::loaded);
            pushControl(slot, rowHeight, 4);
        }
        else if (hybrid)
        {
            juce::String midiName = "None";
            const auto inputID = session.midiInputID(target);
            if (inputID.isNotEmpty())
            {
                midiName = "Unavailable";
                for (const auto& device : session.midiInputs())
                    if (device.identifier == inputID) midiName = device.name;
            }
            auto& midi = addButton("MIDI: " + midiName, "Choose the MIDI input for this MIDI track", [this] { if (onInputMenu) onInputMenu(); });
            menuAnchor::mark(midi, "input");
            pushControl(midi, 24, 4);
        }
        else if (role == ProjectSession::TrackRole::output)
        {
            // D150: the instrument's output it plays; in danger when the instrument has none with that number.
            const bool missing = session.missingOutput(target).isNotEmpty();
            const auto name = session.outputSource(target);
            auto& source = addButton(name, missing ? "This instrument has n" + name.substring(1) + ". The channel is silent."
                : "Output " + name + " of the instrument on " + session.trackName(session.outputInstrument(target)), [] {});
            source.setEnabled(false);
            if (missing) source.setColour(juce::TextButton::textColourOffId, palette::danger);
            pushControl(source, 24, 4);
        }
        else
        {
            auto& source = addButton(role == ProjectSession::TrackRole::fx ? "Aux sends" : "Track outputs",
                                     "Routing channels hold no clips, MIDI input or instrument", [] {});
            source.setEnabled(false);
            pushControl(source, 24, 4);
        }
    }

    if (link)
    {
        pushLinkedInstrument(*link);
        finishRebuild();
        return;
    }

    // ---- Trim: a lone channel stage, knob centred with its value underneath --------------
    // The trim is an input stage, so the master never shows one.
    if (!master)
    {
        pushHeading("Trim");
        trimKnob.setValue(session.inputTrimDb(target), juce::dontSendNotification);
        trimValue.setText(dbText(session.inputTrimDb(target)), juce::dontSendNotification);
        {
            auto first = std::make_unique<juce::Component>(), last = std::make_unique<juce::Component>();
            auto& leading = *first;
            auto& trailing = *last;
            makePointerOnly(leading);
            makePointerOnly(trailing);
            addAndMakeVisible(leading);
            addAndMakeVisible(trailing);
            owned.push_back(std::move(first));
            owned.push_back(std::move(last));
            pushRow({ { &leading, 0 }, { &trimKnob, knobColumn }, { &trailing, 0 } }, knobSize, 0);
            // The spacers only reserve width; they are not controls and carry no accessible name.
            leading.setVisible(false);
            trailing.setVisible(false);
        }
        trimValue.setJustificationType(juce::Justification::centred);
        pushControl(trimValue, 14, 2);
    }
    else
    {
        trimKnob.setVisible(false);
        trimValue.setVisible(false);
    }

    // ---- Inserts: FX 1 is the instrument slot when a virtual instrument is loaded ----------
    pushHeading("Inserts");
    // D139: the EQ curve heads the inserts, across the column's full width.
    eqCurve.setTrack(target);
    eqCurve.onOpen = [this](int slot) { if (onEffectOpen) onEffectOpen(slot); };
    pushRow({ { &eqCurve, 0 } }, EqCurveView::height, 4);
    blocks.back().bleed = true;
    // D100: the Plugin slot belongs to MIDI tracks; an audio track's inserts start at FX 1.
    const bool pluginSlot = trackKind::isMidi(target);
    if (pluginSlot)
    {
        const auto instrumentName = session.instrumentName(target);
        auto instrumentSlot = std::make_unique<style::SlotButton>(
            "FX 1: " + (instrumentName == "None" ? juce::String("Choose instrument...") : instrumentName));
        auto& instrument = *instrumentSlot;
        instrument.setTitle(instrument.getButtonText());
        const bool loaded = instrumentName != "None";
        instrument.setButtonText(loaded ? instrumentName : juce::String("Instrument..."));
        instrument.setDescription(loaded ? "Open the instrument editor. Right-click to load, replace or remove it"
                                         : "Choose the instrument for FX 1");
        instrument.setTooltip(instrument.getTitle() + ". " + instrument.getDescription());
        instrument.onMenu = [this] { if (onInstrumentMenu) onInstrumentMenu(); };
        instrument.onClick = [this, loaded]
        {
            if (onEffectOpen && loaded) onEffectOpen(-1);
            else if (onInstrumentPick) onInstrumentPick();
            else if (onInstrumentMenu) onInstrumentMenu();
        };
        makePointerOnly(instrument);
        menuAnchor::mark(instrument, "instrument");
        addAndMakeVisible(instrument);
        owned.push_back(std::move(instrumentSlot));
        // FX 1 is an insert, so it carries the same power glyph as every other slot.
        const bool bypassed = session.instrumentBypassed(target);
        // D88: a quarantined plugin keeps a field body under the danger mark; its power is unavailable.
        const auto instrumentQuarantine = session.slotQuarantine(-1, target);
        const bool instrumentHeld = instrumentQuarantine.isNotEmpty();
        styleSlot(instrument, loaded && !bypassed && !instrumentHeld, bypassed && !instrumentHeld);
        style::setQuarantineMark(instrument, instrumentHeld);
        // D81: a frozen slot is unloaded and locked: flat, with its reason as the tooltip.
        const bool instrumentFrozen = session.insertFrozen(target, -1);
        if (instrumentFrozen)
        {
            instrument.setButtonText(instrument.getButtonText() + juce::String::fromUTF8(" \xc2\xb7 frozen"));
            instrument.setEnabled(false);
            instrument.setTooltip(ProjectSession::frozenMessage);
        }
        // D83: a disabled track's plugins are unloaded; opening one says why (the click still reaches the session).
        if (loaded && !instrumentFrozen && session.trackDisabled(target))
        {
            instrument.setButtonText(instrument.getButtonText() + juce::String::fromUTF8(" \xc2\xb7 off"));
            instrument.setTooltip(trackDisable::message);
        }
        if (instrumentHeld) instrument.setTooltip(ProjectSession::quarantineMessage(instrumentName, instrumentQuarantine));
        auto power = std::make_unique<style::PowerButton>("FX 1 instrument power");
        auto& toggle = *power;
        toggle.setToggleState(loaded && !bypassed && !instrumentHeld && !instrumentFrozen, juce::dontSendNotification);
        toggle.setEnabled(loaded && !instrumentHeld && !instrumentFrozen);
        toggle.onClick = [this]
        {
            const juce::ScopedValueSetter<bool> guard(inControlCallback, true);
            if (onInstrumentBypass) onInstrumentBypass();
            triggerAsyncUpdate();
        };
        addAndMakeVisible(toggle);
        owned.push_back(std::move(power));
        // UI10: insert rows keep the same 4 px of air as the send rows below.
        pushRow({ { &instrument, 0 }, { &toggle, powerColumn } }, rowHeight, 3);
        if (loaded && !instrumentFrozen) pushPluginLatency(-1);
    }
    const auto effectNames = session.effectNames(target);
    const int firstEffectSlot = pluginSlot ? 2 : 1;
    // D81: the freeze point sits among the inserts of a track that holds parts.
    const bool freezable = trackRole::acceptsClips(role) || role == ProjectSession::TrackRole::output;
    const bool trackFrozen = freezable && session.trackFrozen(target);
    const int freezePoint = freezable ? session.freezePoint(target) : -1;
    freezeSlots.clear();
    freezePreview = -1;
    for (int i = 0; i < effectNames.size(); ++i)
    {
        const int slot = i;
        if (i == freezePoint) pushFreezePoint(trackFrozen);
        const bool bypassed = session.effectBypassed(slot, target);
        auto openButton = std::make_unique<style::SlotButton>("FX " + juce::String(firstEffectSlot + i) + ": " + effectNames[i]);
        auto& open = *openButton;
        open.setTitle(open.getButtonText());
        open.setButtonText(effectNames[i]);
        open.setDescription("Open this insert's editor. Right-click for bypass, order, insert and remove");
        open.setTooltip(open.getTitle() + ". " + open.getDescription());
        open.onMenu = [this, slot] { if (onEffectMenu) onEffectMenu(slot); };
        open.onClick = [this, slot] { if (onEffectOpen) onEffectOpen(slot); };
        makePointerOnly(open);
        menuAnchor::mark(open, "effect:" + juce::String(slot));
        addAndMakeVisible(open);
        owned.push_back(std::move(openButton));
        const auto quarantine = session.slotQuarantine(slot, target);
        const bool held = quarantine.isNotEmpty();
        styleSlot(open, !bypassed && !held, bypassed && !held);
        style::setQuarantineMark(open, held);
        if (held) open.setTooltip(ProjectSession::quarantineMessage(effectNames[i], quarantine));
        const bool slotFrozen = session.insertFrozen(target, slot); // D81
        if (slotFrozen)
        {
            open.setButtonText(open.getButtonText() + juce::String::fromUTF8(" \xc2\xb7 frozen"));
            open.setEnabled(false);
            open.setTooltip(ProjectSession::frozenMessage);
        }
        else if (session.trackDisabled(target)) // D83
        {
            open.setButtonText(open.getButtonText() + juce::String::fromUTF8(" \xc2\xb7 off"));
            open.setTooltip(trackDisable::message);
        }
        freezeSlots.push_back(&open);
        auto power = std::make_unique<style::PowerButton>("Insert " + juce::String(firstEffectSlot + i) + " power");
        auto& toggle = *power;
        toggle.setToggleState(!bypassed && !held && !slotFrozen, juce::dontSendNotification);
        toggle.setEnabled(!held && !slotFrozen);
        toggle.onClick = [this, slot]
        {
            const juce::ScopedValueSetter<bool> guard(inControlCallback, true);
            if (onEffectBypass) onEffectBypass(slot);
            triggerAsyncUpdate();
        };
        addAndMakeVisible(toggle);
        owned.push_back(std::move(power));
        pushRow({ { &open, 0 }, { &toggle, powerColumn } }, rowHeight, 3);
        if (!slotFrozen) pushPluginLatency(slot);
    }
    if (freezable && freezePoint >= effectNames.size()) pushFreezePoint(trackFrozen);
    auto& addEffect = addButton("Add audio effect...", "Load a VST3 or Audio Unit effect after the instrument",
                                [this] { if (onEffectMenu) onEffectMenu(-1); });
    addEffect.setButtonText("+");
    menuAnchor::mark(addEffect, "effect:-1");
    pushControl(addEffect, rowHeight, 3);

    // The master sums every channel and ends the signal path, so it has no sends at all.
    if (role != ProjectSession::TrackRole::master)
    {
        // ---- Sends: one row per FX or bus track, created and adjusted in a single step -------------
        pushHeading("Sends");
        if (trackRole::acceptsSends(role))
        {
            const auto buses = session.fxBuses();
            const auto existing = session.sends(target);
            for (const auto& bus : buses)
            {
                const int aux = bus.bus;
                const auto send = findSend(existing, aux);
                // As on a mixer strip, only assigned sends get a row; the "+" below creates the others.
                if (!send) continue;
                auto slot = std::make_unique<style::SlotButton>(bus.name);
                auto& name = *slot;
                name.setTitle(bus.name);
                name.setDescription(onShowSend ? "Show this send's channel in the second strip. Right-click for mute, level, placement or remove"
                                               : "Open this send's menu: mute, level, placement or remove");
                name.setTooltip(name.getDescription());
                name.onMenu = [this] { if (onSendsMenu) onSendsMenu(); };
                name.onClick = [this, aux]
                {
                    if (onShowSend) { onShowSend(aux); triggerAsyncUpdate(); }
                    else if (onSendsMenu) onSendsMenu();
                };
                makePointerOnly(name);
                addAndMakeVisible(name);
                owned.push_back(std::move(slot));
                if (shownDestination && shownDestination() == aux) marked = &name;
                styleSlot(name, send->enabled, !send->enabled);
                menuAnchor::mark(name, "sends");
                auto& level = addKnob("Send level to " + bus.name, "Send level in dB into this FX or bus track",
                                      -60.0, 24.0, send->levelDb,
                                      [this, aux](double value)
                                      {
                                          const auto current = findSend(session.sends(target), aux);
                                          if (!current) return;
                                          if (onResult) onResult(session.setSend(target, aux, current->enabled, value, current->preFader));
                                      });
                level.onAutomationMenu = [this, aux, knob = &level]
                { showAutomationMenu(session.sendAutomationKey(target, aux), *knob); };
                auto placement = std::make_unique<style::TapButton>("Send to " + bus.name + " placement");
                auto& choose = *placement;
                choose.setPreFader(send->preFader);
                choose.onClick = [this, aux]
                {
                    const auto current = findSend(session.sends(target), aux);
                    if (!current) return;
                    if (onResult) onResult(session.setSend(target, aux, current->enabled, current->levelDb, !current->preFader));
                    notifyChanged();
                };
                addAndMakeVisible(choose);
                owned.push_back(std::move(placement));
                auto value = std::make_unique<juce::Label>();
                auto& readout = *value;
                readout.setTitle("Send level to " + bus.name + " in dB");
                readout.setFont(style::font(style::metrics::small));
                readout.setColour(juce::Label::textColourId, palette::secondary);
                readout.setJustificationType(juce::Justification::centredRight);
                readout.setText(dbText(send->levelDb, -60.0), juce::dontSendNotification);
                makePointerOnly(readout);
                addAndMakeVisible(readout);
                owned.push_back(std::move(value));
                // The knob keeps its own dB readout in step while it is dragged.
                level.onValueChange = [this, aux, readout = &readout, knob = &level]
                {
                    readout->setText(dbText(knob->getValue(), -60.0), juce::dontSendNotification);
                    const auto current = findSend(session.sends(target), aux);
                    if (!current) return;
                    if (onResult) onResult(session.setSend(target, aux, current->enabled, knob->getValue(), current->preFader));
                    if (onLiveChanged) onLiveChanged();
                };
                liveSends.push_back({ aux, &level, &readout });
                // A send can be bypassed like an insert, so it ends in the same power glyph.
                auto power = std::make_unique<style::PowerButton>("Send to " + bus.name + " power");
                auto& toggle = *power;
                toggle.setToggleState(send->enabled, juce::dontSendNotification);
                toggle.onClick = [this, aux]
                {
                    const auto current = findSend(session.sends(target), aux);
                    if (!current) return;
                    if (onResult) onResult(session.setSend(target, aux, !current->enabled, current->levelDb, current->preFader));
                    notifyChanged();
                };
                addAndMakeVisible(toggle);
                owned.push_back(std::move(power));
                // As on a mixer strip: placement, level knob and dB above; slot and power below.
                pushRow({ { &choose, placementColumnSend }, { &level, sendKnobColumn }, { &readout, 0 } }, sendKnobColumn, 2);
                pushRow({ { &name, 0 }, { &toggle, powerColumn } }, rowHeight, 3);
            }
            for (const auto& send : existing)
                if (!send.resolved)
                {
                    auto& name = addButton("Unresolved bus " + juce::String(send.bus + 1),
                                           "This send points at a missing FX return", [this] { if (onSendsMenu) onSendsMenu(); });
                    styleSlot(name, false, true);
                    menuAnchor::mark(name, "sends");
                    pushRow({ { &name, 0 } }, rowHeight, 3);
                }
            // As on a mixer strip: an empty send keeps its upper row, disabled (placement, knob, dB), so the
            // place of the next send reads before it exists; its "+" opens the sends menu, which sends to an
            // existing FX or bus track or creates one.
            auto emptyTap = std::make_unique<style::TapButton>("Empty send placement");
            emptyTap->setTitle("Empty send placement");
            emptyTap->setEnabled(false);
            addAndMakeVisible(*emptyTap);
            auto& emptyKnob = addKnob("Empty send level", "Add a send to set its level", -60.0, 24.0, 0.0, {});
            emptyKnob.setEnabled(false);
            auto emptyValue = std::make_unique<juce::Label>();
            emptyValue->setFont(style::font(style::metrics::small));
            emptyValue->setColour(juce::Label::textColourId, palette::secondary.withMultipliedAlpha(0.5f));
            emptyValue->setJustificationType(juce::Justification::centredRight);
            emptyValue->setText(dbText(0.0, -60.0), juce::dontSendNotification);
            emptyValue->setTitle("Empty send level value");
            makePointerOnly(*emptyValue);
            addAndMakeVisible(*emptyValue);
            pushRow({ { emptyTap.get(), placementColumnSend }, { &emptyKnob, sendKnobColumn }, { emptyValue.get(), 0 } }, sendKnobColumn, 2);
            owned.push_back(std::move(emptyTap));
            owned.push_back(std::move(emptyValue));
            auto& newSend = addButton("New send...",
                                      "Sends: send to an FX or bus track, or create one",
                                      [this] { if (onSendsMenu) onSendsMenu(); else if (onNewSend) onNewSend(); });
            newSend.setButtonText("+");
            menuAnchor::mark(newSend, "newSend");
            pushControl(newSend, rowHeight, 3);
        }
        else
        {
            auto& row = addButton("FX returns feed from sends only", "An FX return cannot send into another return", [] {});
            row.setButtonText("No sends");
            row.setEnabled(false);
            pushControl(row, rowHeight, 3);
        }
    }

    // ---- Automation: the channel's mode chip, the full strip width (D62) ---------------------
    pushHeading("Automation");
    modeChip.onClick = [this] { if (onAutomationModeMenu) onAutomationModeMenu(target, modeChip); };
    syncMode();
    pushControl(modeChip, rowHeight, 3);

    // ---- Pan and width, immediately before the fader ------------------------------------
    // The master keeps the ordinary pan and no width control: listening in mono is the MONO button.
    pushHeading(master ? juce::String("Pan") : juce::String("Pan / Width"));
    panKnob.setValue(session.trackPan(target), juce::dontSendNotification);
    panValue.setText(panText(session.trackPan(target)), juce::dontSendNotification);
    widthKnob.setValue(session.trackWidth(target), juce::dontSendNotification);
    widthValue.setText(widthText(session.trackWidth(target)), juce::dontSendNotification);
    widthKnob.setVisible(!master);
    widthValue.setVisible(!master);
    // Knobs close together, each with its value label underneath (as on a mixer strip).
    constexpr int panWidthColumn = 40;
    if (master)
    {
        pushRow({ { &panKnob, panWidthColumn } }, knobSize, 0, true);
        pushRow({ { &panValue, panWidthColumn } }, 16, 8, true);
    }
    else
    {
        pushRow({ { &panKnob, panWidthColumn }, { &widthKnob, panWidthColumn } }, knobSize, 0, true);
        pushRow({ { &panValue, panWidthColumn }, { &widthValue, panWidthColumn } }, 16, 8, true);
    }

    // ---- Fader and meter: the long throw is the only title-less control ------------------
    faderSlider.setValue(session.trackGainDb(target), juce::dontSendNotification);
    if (trackRole::usesTrackColour(role)) faderSlider.removeColour(juce::Slider::thumbColourId);
    else faderSlider.setColour(juce::Slider::thumbColourId, roleColour(role));
    faderValue.setText(dbText(session.trackGainDb(target)), juce::dontSendNotification);
    Block fader;
    fader.kind = BlockKind::fader;
    fader.columns[0] = { &faderSlider, 0 };
    fader.columns[1] = { &faderValue, 0 };
    fader.height = faderMinimumHeight;
    fader.gapAfter = 8;
    blocks.push_back(std::move(fader));

    // ---- Mute and solo (mute and mono on the master), then the output destination --------
    muteButton.setToggleState(session.trackMuted(target), juce::dontSendNotification);
    soloButton.setToggleState(session.trackSoloed(target), juce::dontSendNotification);
    if (role == ProjectSession::TrackRole::master)
    {
        // The master keeps mute, has no meaningful solo, and adds the mono listen.
        soloButton.setVisible(false);
        monoButton.setVisible(true);
        monoButton.setToggleState(session.masterMono(), juce::dontSendNotification);
        monoButton.setTooltip(session.masterMono() ? "Mono listening on" : "Mono listening off");
        pushRow({ { &muteButton, 0 }, { &monoButton, 0 } }, 22, 3);
    }
    else
    {
        soloButton.setVisible(true);
        monoButton.setVisible(false);
        pushRow({ { &muteButton, 0 }, { &soloButton, 0 } }, 22, 3);
    }
    pushHeading("Output");
    outputButton.setButtonText(session.audioOutputName(target));
    outputButton.setDescription(role == ProjectSession::TrackRole::master
        ? "Choose the hardware output the master feeds"
        : "Choose the master output or a subgroup bus for this channel");
    outputButton.setTooltip("Output: " + session.audioOutputName(target));
    pushControl(outputButton, rowHeight, 4);
    if (onShowSend && !master && shownDestination && shownDestination() == -1) marked = &outputButton;
    finishRebuild();
}

// D151: a linked track's strip after its MIDI input: the instrument it plays, the channel, mute and solo.
void ChannelStrip::pushLinkedInstrument(const ProjectSession::TrackLink& link)
{
    pushHeading("Inserts");
    const bool lost = link.problem.isNotEmpty(), frozen = session.trackFrozen(target);
    const auto suffix = frozen ? juce::String::fromUTF8(" \xc2\xb7 frozen") : session.trackDisabled(target) ? juce::String::fromUTF8(" \xc2\xb7 off") : juce::String();
    const auto slot = [&](const juce::String& text, const juce::String& title, const juce::String& tip, const char* anchor) -> style::SlotButton&
    {
        auto made = std::make_unique<style::SlotButton>(text);
        auto& button = *made;
        button.setTitle(title);
        button.setTooltip(frozen ? juce::String(ProjectSession::frozenMessage) : tip);
        button.setEnabled(!frozen);
        makePointerOnly(button);
        menuAnchor::mark(button, anchor);
        addAndMakeVisible(button);
        owned.push_back(std::move(made));
        return button;
    };
    auto& instrument = slot((lost ? juce::String("No instrument") : link.trackName) + suffix,
                            lost ? juce::String("Linked instrument: none") : "Linked instrument: " + link.instrumentName + " on " + link.trackName,
                            lost ? link.problem : "Plays " + link.instrumentName + " on " + link.trackName + ". Click to open its window; right-click to choose another or unlink", "instrument");
    styleSlot(instrument, !lost && !frozen && !session.trackDisabled(target));
    if (lost) instrument.setColour(juce::TextButton::textColourOffId, palette::danger);
    instrument.onMenu = [this] { if (onInstrumentMenu) onInstrumentMenu(); };
    instrument.onClick = [this, lost]
    {
        if (lost) { if (onInstrumentMenu) onInstrumentMenu(); }
        else if (onEffectOpen) onEffectOpen(-1);
    };
    pushControl(instrument, rowHeight, 4);
    auto& channel = slot("Channel " + juce::String(link.channel) + juce::String::fromUTF8(" \xe2\x96\xbe"), "Linked MIDI channel: " + juce::String(link.channel),
                         "MIDI channel this track plays on. Click to change it", "linkedChannel");
    styleSlot(channel, false);
    channel.onClick = channel.onMenu = [this] { if (onLinkedChannel) onLinkedChannel(); };
    pushControl(channel, rowHeight, 3);
    pushHeading("Output");
    muteButton.setToggleState(session.trackMuted(target), juce::dontSendNotification);
    soloButton.setToggleState(session.trackSoloed(target), juce::dontSendNotification);
    soloButton.setVisible(true);
    monoButton.setVisible(false);
    pushRow({ { &muteButton, 0 }, { &soloButton, 0 } }, rowHeight, 4); // the name boxes of both columns stay level
}

void ChannelStrip::finishRebuild()
{
    pushControl(nameBox, rowHeight, 2);
    const auto previous = natural;
    layoutContent();
    repaint();
    if (natural != previous && onLayoutChanged) onLayoutChanged();
}

namespace
{
juce::String linkSignature(const std::optional<ProjectSession::TrackLink>& link)
{ return link ? "|link" + link->label() + link->instrumentName + link->problem : juce::String(); }
}

juce::String ChannelStrip::modelSignature() const
{
    const auto identity = currentChannel();
    if (!identity.isValid()) return "none";
    juce::String signature = identity["id"].toString() + (columnOnly() ? "c" : "") + "|to" + juce::String(shownDestination ? shownDestination() : -2)
        + "|" + session.trackName(identity) + "|" + juce::String(static_cast<int>(session.role(identity)))
        + "|icon" + (trackIcons::shown(session.applicationSettings(), trackIcons::channelStrip) ? trackIcons::read(identity) : juce::String()) // D149
        + "|" + session.instrumentName(identity) + "|" + session.audioOutputName(identity)
        + "|ib" + juce::String(session.instrumentBypassed(identity) ? "1" : "0") + "|iq" + session.slotQuarantine(-1, identity)
        + "|" + session.midiInputID(identity) + "|" + session.audioInputID(identity) + session.audioInputName(identity)
        + "|ara" + session.trackAra(identity).id + session.trackAra(identity).problem // D123
        + "|arm" + juce::String(session.recordArmed(identity) ? "1" : "0")
        + "|mon" + juce::String(session.monitoring(identity) ? "1" : "0") + juce::String(static_cast<int>(session.monitorMode(identity)))
        + (session.audioMonitoring(identity) ? "a" : "")
        + "|rec" + juce::String(session.recordingOn(identity) ? "1" : "0")
        + "|busy" + juce::String(session.isRecording() ? "1" : "0")
        + "|tf" + juce::String(session.ownFollowsTransposition(identity) ? "1" : "0")
        // D81: the freeze point's place and the frozen state rebuild the insert rows.
        + "|fz" + juce::String(session.trackFrozen(identity) ? (session.freezeStale(identity) ? "s" : "1") : "0")
        + juce::String(session.freezePoint(identity)) + "|fr" + juce::String(session.trackFrozen(identity) ? 0 : session.freezeRefusal(identity).length())
        + "|off" + juce::String(session.trackDisabled(identity) ? "1" : "0") // D83
        + linkSignature(session.trackLink(identity)) // D151
        + (session.role(identity) == ProjectSession::TrackRole::output ? "|out" + session.outputSource(identity) + session.trackName(session.outputInstrument(identity)) : juce::String()); // D150
    const auto effects = session.effectNames(identity);
    for (const auto& name : effects) signature += "|fx:" + name;
    for (int slot = 0; slot < effects.size(); ++slot)
        signature += (session.effectBypassed(slot, identity) ? "|byp" : "|on") + session.slotQuarantine(slot, identity);
    for (const auto& send : session.sends(identity))
        signature += "|send:" + sendSignature(send) + "," + juce::String(send.levelDb, 1)
            + (send.enabled ? "1" : "0") + (send.preFader ? "p" : "o");
    signature += "|auto" + juce::String(session.automatedParameterCount(identity));
    signature += "|m" + juce::String(session.trackMuted(identity) ? "1" : "0")
        + "|s" + juce::String(session.trackSoloed(identity) ? "1" : "0");
    if (session.role(identity) == ProjectSession::TrackRole::master)
        signature += "|mono" + juce::String(session.masterMono() ? "1" : "0");
    signature += "|g" + juce::String(session.trackGainDb(identity), 2) + "|p" + juce::String(session.trackPan(identity), 3)
        + "|t" + juce::String(session.inputTrimDb(identity), 2)
        + "|w" + juce::String(session.trackWidth(identity), 3);
    const auto latency = session.trackLatency(identity);
    signature += "|latency:" + juce::String(latency.chainSamples) + ":" + juce::String(latency.pdcWaitSamples)
        + ":" + juce::String(latency.sampleRate) + ":" + juce::String(session.trackTimeOffsetMs(identity));
    for (int slot = -1; slot < effects.size(); ++slot)
        signature += ":" + juce::String(session.pluginLatencySeconds(identity, slot), 9);
    return signature;
}

void ChannelStrip::refresh()
{
    if (inControlCallback) { triggerAsyncUpdate(); return; }
    if (gestureActive()) return;
    if (modelSignature() != renderedSignature) rebuild();
    else syncMode();
}

void ChannelStrip::notifyChanged()
{
    const juce::ScopedValueSetter<bool> guard(inControlCallback, true);
    if (onChanged) onChanged();
    triggerAsyncUpdate();
}

bool ChannelStrip::gestureActive() const
{
    for (auto* child : getChildren())
        if (child->isVisible() && child->isMouseButtonDown()) return true;
    return false;
}

void ChannelStrip::applyTrim()
{
    if (empty || !target.isValid()) return;
    trimValue.setText(dbText(trimKnob.getValue()), juce::dontSendNotification);
    if (auto result = session.setInputTrimDb(target, trimKnob.getValue()); result.failed())
        if (onResult) onResult(result);
    if (onLiveChanged) onLiveChanged();
    repaint();
}

void ChannelStrip::applyPan()
{
    if (empty || !target.isValid()) return;
    panValue.setText(panText(panKnob.getValue()), juce::dontSendNotification);
    if (auto result = session.setTrackPan(target, panKnob.getValue()); result.failed())
        if (onResult) onResult(result);
    if (onLiveChanged) onLiveChanged();
}

void ChannelStrip::applyWidth()
{
    if (empty || !target.isValid()) return;
    widthValue.setText(widthText(widthKnob.getValue()), juce::dontSendNotification);
    if (auto result = session.setTrackWidth(target, widthKnob.getValue()); result.failed())
        if (onResult) onResult(result);
    if (onLiveChanged) onLiveChanged();
}

void ChannelStrip::applyFader()
{
    if (empty || !target.isValid()) return;
    const auto db = faderSlider.getValue();
    faderValue.setText(dbText(db), juce::dontSendNotification);
    if (auto result = session.setTrackGainDb(target, db); result.failed())
        if (onResult) onResult(result);
    if (onLiveChanged) onLiveChanged();
}

void ChannelStrip::syncValues()
{
    if (empty || !target.isValid() || gestureActive() || inControlCallback) return;
    if (trimKnob.isVisible())
    {
        trimKnob.setValue(session.inputTrimDb(target), juce::dontSendNotification);
        trimValue.setText(dbText(trimKnob.getValue()), juce::dontSendNotification);
    }
    panKnob.setValue(session.trackPan(target), juce::dontSendNotification);
    panValue.setText(panText(panKnob.getValue()), juce::dontSendNotification);
    if (widthKnob.isVisible())
    {
        widthKnob.setValue(session.trackWidth(target), juce::dontSendNotification);
        widthValue.setText(widthText(widthKnob.getValue()), juce::dontSendNotification);
    }
    faderSlider.setValue(session.trackGainDb(target), juce::dontSendNotification);
    faderValue.setText(dbText(faderSlider.getValue()), juce::dontSendNotification);
    const auto current = session.sends(target);
    for (const auto& entry : liveSends)
        if (const auto found = findSend(current, entry.bus))
        {
            entry.level->setValue(found->levelDb, juce::dontSendNotification);
            entry.readout->setText(dbText(found->levelDb, -60.0), juce::dontSendNotification);
        }
}

void ChannelStrip::syncMode()
{
    if (empty || !target.isValid()) return;
    modeChip.show(session.automationMode(target), session.automationWriting(target), session.automationRead(),
                  commandShortcut ? commandShortcut(command::automationModeCycle) : juce::String());
}

void ChannelStrip::timerCallback()
{
    if (!isShowing()) return;
    // D109: the second strip's channel can appear while it is blank.
    if (empty || !target.isValid())
    {
        if (++tick % 4 == 0 && modelSignature() != renderedSignature) rebuild();
        return;
    }
    // Selection and model changes made outside the strip converge here without fighting a drag;
    // the signature costs ~30 session queries, so it is compared every 4th tick only.
    if (++tick % 4 == 0 && !gestureActive() && modelSignature() != renderedSignature) rebuild();
    syncMode();
    const auto reading = session.trackMeter(target);
    const auto shown = [this] { return std::tuple(ballistics.peakL, ballistics.peakR, ballistics.holdL, ballistics.holdR, clipTicks > 0); };
    const auto before = shown();
    ballistics.update(reading);
    if (reading.clipped) clipTicks = 30;
    else if (clipTicks > 0) --clipTicks;
    if (const auto r = session.gainReductionDb(target); !juce::approximatelyEqual(r, reduction))
    {
        reduction = r;
        repaint(reductionArea.expanded(2));
    }
    if (before == shown()) return; // a resting meter repaints nothing
    if (meterArea.isEmpty()) repaint();
    else repaint(meterArea.expanded(0, 18));
}

juce::String ChannelStrip::selectedChannelName() const { return renderedName; }
bool ChannelStrip::showsEmptyState() const { return empty; }

juce::StringArray ChannelStrip::sectionTitles() const
{
    juce::StringArray titles;
    for (const auto& block : blocks)
        if (block.kind == BlockKind::heading) titles.add(block.heading);
    return titles;
}

int ChannelStrip::controlCount() const
{
    // Interactive controls only: buttons and knobs actually shown for the current channel.
    int count = 0;
    for (auto* child : getChildren())
        if (child->isVisible() && (dynamic_cast<juce::Button*>(child) != nullptr || dynamic_cast<juce::Slider*>(child) != nullptr))
            ++count;
    return count;
}
}
