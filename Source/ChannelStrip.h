#pragma once
#include "AutomationMenu.h"
#include "ProjectSession.h"
#include "ComposerTheme.h"
#include "AutomationControls.h"
#include "EqCurveView.h"
#include <ComposerStyle.h>
#include <ComposerStyleChannel.h>
#include <ComposerStyleTrackIcons.h>

namespace composer
{
// Readouts shared by the D25 strip and the D56 mixer.
namespace channelText
{
// One decimal place without a negative zero: a channel at unity reads "0.0 dB".
inline juce::String dbText(double db, double floorDb = -100.0)
{
    if (db <= floorDb) return "-inf dB";
    return juce::String(std::abs(db) < 0.05 ? 0.0 : db, 1) + " dB";
}
// Width reads as a percentage: 0% mono, 100% unchanged stereo.
inline juce::String widthText(double width) { return juce::String(juce::roundToInt(width * 100.0)) + "%"; }
inline juce::String panText(double pan)
{
    if (std::abs(pan) < 0.005) return "C";
    return (pan < 0 ? "L" : "R") + juce::String(juce::roundToInt(std::abs(pan) * 100.0));
}
}

// A mixer strip's own colour (its name box): a part track's effective colour (including the default
// track colour), or a bus folder's colour on its bus. Other routing channels keep their role accent.
inline std::optional<juce::Colour> channelColour(const ProjectSession& session, const juce::ValueTree& channel)
{
    if (!channel.isValid()) return std::nullopt;
    const auto role = session.role(channel);
    if (trackRole::usesTrackColour(role)) return session.trackColour(channel);
    if (role == ProjectSession::TrackRole::bus)
        for (const auto& folder : session.folders())
            if (folder.bus == channel && folder.colour.getAlpha() > 0) return folder.colour;
    return std::nullopt;
}

// D109: the strip is a header (name and TRACK block, full width) over a narrow signal-chain column in its
// left half; a second ChannelStrip with a channel source is a column only and fills the right half.
//
// D25: the selected channel's complete strip, placed left of the sequencer and independent of
// the fixed arrangement header column and of the piano roll.
//
// The strip is a view of the Tracktion channel, never a parallel model: names, roles, insert
// chains, sends, output, trim, pan, fader, mute/solo and meters are all read from and written to
// the session. Only the display ballistics (peak decay, hold, clip latch) live here.
//
// Controls are pointer-only on purpose: hover and active states carry the feedback, and every
// strip operation stays reachable through the shared command registry for keyboard users.
class ChannelStrip final : public juce::Component, private juce::Timer, private juce::AsyncUpdater
{
public:
    explicit ChannelStrip(ProjectSession&);
    ~ChannelStrip() override;
    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override; // D81: where a dragged freeze point would land
    void resized() override;
    // Rebuilds the strip for the current selection. Cheap and idempotent; a drag keeps its control.
    void refresh();
    void syncValues();
    int timeOffsetTop() const { return timeOffset.getY(); }
    void editTimeOffset() { timeOffset.showTextBox(); }
    void setTimeOffsetHint(const juce::String& binding)
    { timeOffset.setTooltip("Track time offset" + (binding.isEmpty() ? binding : " (" + binding + ")") + ". Negative plays earlier, positive later. Double-click or Option-click resets to zero."); }
    // D109: the second strip shows the channel `source` names and stays blank for an invalid one.
    // Set it before the first refresh; the strip never reads the selection afterwards.
    std::function<juce::ValueTree()> channelSource;
    juce::ValueTree channel() const { return target; }
    // D109, left strip: the aux bus whose send the second strip shows (-1 the output, -2 none), and the
    // request to show another (-1 returns to the output). With onShowSend set, a right click keeps the menus.
    std::function<int()> shownDestination;
    std::function<void(int)> onShowSend;
    // The control marked as feeding the second strip.
    juce::Component* destinationMark() const { return marked; }
    // D109: name, Track, Input, Trim, Inserts, Sends, Automation, Pan (with fader and M/S), Output. The host
    // gives both strips the taller of each, so equal sections start at the same height.
    static constexpr int columnGapWidth = 0;
    // The header sections' height: where the second column starts.
    int headerHeight() const { return headerRows; }
    static constexpr int sectionCount = 9;
    using Sections = std::array<int, sectionCount>;
    const Sections& naturalSections() const { return natural; }
    void alignSections(const Sections& minimums, int columnHeight);
    // Content height for the scrolling host; the strip itself never clips a section away.
    int preferredHeight() const { return contentHeight; }
    juce::String selectedChannelName() const;
    bool showsEmptyState() const;
    // Read-only description of the rendered headings and control count.
    juce::StringArray sectionTitles() const;
    int controlCount() const;

    std::function<void()> onInputMenu, onInstrumentMenu, onSendsMenu, onOutputMenu;
    std::function<void()> onLinkedChannel;  // D151: the channel slot of a linked track
    std::function<void()> onInstrumentPick; // UI10.7: an empty instrument slot opens the picker
    std::function<void()> onAraSlot, onAraMenu; // D123: the audio track's ARA slot (click, right click)
    std::function<void()> onNewSend; // create an FX return with an effect and send into it
    std::function<void(int)> onEffectMenu;      // -1: add an insert; otherwise that slot
    std::function<void(int)> onEffectOpen;      // left click on an insert slot: open its editor
    std::function<void()> onInstrumentBypass;   // power glyph on the FX 1 instrument slot
    std::function<void(int)> onEffectBypass;    // slot
    std::function<void(int, int)> onEffectMove; // slot, delta
    std::function<void(const juce::Result&)> onResult;
    // D100: a registry command on this channel (the owner selects it first).
    std::function<void(int, const juce::ValueTree&)> onTrackCommand;
    std::function<void(const juce::ValueTree&, juce::Rectangle<int> screen)> onTrackIcon; // D149: a double-click on the icon
    std::function<void()> onChanged;
    std::function<void()> onLiveChanged;
    // D62: the mode chip was pressed; the host shows the mode menu there.
    std::function<void(const juce::ValueTree&, juce::Component&)> onAutomationModeMenu;
    // D66: the Record row was pressed; the host shows the track record-mode menu there.
    std::function<void(const juce::ValueTree&, juce::Component&)> onRecordModeMenu;
    // D61: live bindings for the automation menus.
    std::function<juce::String(int)> commandShortcut;
    void showAutomationMenu(const juce::String& key, juce::Component& anchor);
    // Asks the host to re-run its layout when a rebuild changed the strip's content height.
    std::function<void()> onLayoutChanged;

    // The level meter mapped onto the fader's own law, so 0 dB on the cap meets 0 dB on the meter.
    static float faderFraction(juce::Slider& fader, float meterFraction);
    static float faderFractionForDb(juce::Slider& fader, double db)
    { return static_cast<float>(fader.valueToProportionOfLength(db)); }

    // The width knob's range, default and accessible text; the kit paints and glides it.
    class WidthKnob : public style::WidthKnob
    {
    public:
        WidthKnob();
    };


private:
    enum class BlockKind { heading, control, fader };
    struct Column
    {
        juce::Component* component = nullptr;
        int width = 0; // 0 = share the remaining width
    };
    struct Block
    {
        BlockKind kind = BlockKind::control;
        juce::String heading;
        std::array<Column, 5> columns {};
        int height = 24, gapAfter = 4;
        bool centred = false; // columns grouped in the middle of the strip
        bool bleed = false;   // D139: the row spans the column's full width, without its gutters
    };

    void timerCallback() override;
    void handleAsyncUpdate() override { refresh(); }
    // Host refreshes may rebuild this component, so a control never rebuilds itself while its
    // own click handler is still on the stack; the view converges on the next message instead.
    void notifyChanged();
    bool inControlCallback = false;
    void rebuild();
    void pushLinkedInstrument(const ProjectSession::TrackLink&);
    void finishRebuild();
    void layoutContent();
    Sections measureSections() const;
    juce::ValueTree currentChannel() const { return channelSource ? channelSource() : session.selectedTrackIdentity(); }
    Sections natural {}, minimum {};
    juce::Component* marked = nullptr;
    int headerRows = 0, columnTop = 0, columnTarget = 0;
    bool columnOnly() const { return channelSource != nullptr; }
    int chainWidth() const { return columnOnly() ? getWidth() : (getWidth() - columnGapWidth) / 2; }
    style::ChannelNameLabel nameBox; // the channel's name at the foot of its column, tinted like the mixer's
    void applyTrim();
    void pushPluginLatency(int slot);
    void applyPan();
    void applyWidth();
    void applyFader();
    void syncMode();
    bool gestureActive() const;
    juce::String modelSignature() const;
    void showEmptyState(bool);
    // Every strip control is pointer-only; the command registry owns keyboard operation.
    void makePointerOnly(juce::Component&);
    juce::TextButton& addButton(const juce::String& text, const juce::String& description, std::function<void()> action);
    // Active slots carry the content colour; inactive or bypassed slots stay on the field colour.
    void styleSlot(juce::TextButton&, bool active, bool muted = false);
    // D81: the insert slots in order (the freeze point is dragged between them) and the drag's landing place.
    std::vector<juce::Component*> freezeSlots;
    int freezePreview = -1;
    void pushFreezePoint(bool frozen);
    automationMenu::WithMenu<juce::Slider>& addKnob(const juce::String& name, const juce::String& description, double minimum, double maximum,
                          double value, std::function<void(double)> action);
    void pushHeading(const juce::String&);
    void pushControl(juce::Component&, int height = 24, int gapAfter = 4);
    // Columns are laid out left to right: a fixed width keeps its size, 0 shares the remainder.
    void pushRow(std::initializer_list<Column>, int height = 24, int gapAfter = 4, bool centred = false);
public:
    // The dB ticks beside a level meter; the mixer puts the labels on the meter's left.
    // `fraction` maps dB to the meter's height; the mixer passes its fader law so both agree.
    static void paintMeterScale(juce::Graphics&, juce::Rectangle<int> meter, bool labelsLeft = false,
                                const std::function<float(double)>& fraction = {});
private:

    ProjectSession& session;
    EqCurveView eqCurve { session }; // D139
    // D149: the selected channel's icon before its name.
    struct IconView final : juce::Component, juce::SettableTooltipClient
    {
        void paint(juce::Graphics& g) override { style::drawTrackIcon(g, icon, getLocalBounds().toFloat(), palette::secondary); }
        void mouseDoubleClick(const juce::MouseEvent&) override { if (onOpen) onOpen(); }
        juce::String icon;
        std::function<void()> onOpen;
    } iconView;
    juce::Label nameLabel, emptyLabel, trimValue, panValue, widthValue, faderValue;
    juce::Slider trimKnob, timeOffset;
    // D61: pan, fader, width and send levels open their automation menu on a right click.
    automationMenu::WithMenu<juce::Slider> panKnob, faderSlider;
    juce::Label chainLatency, pdcWait;
    automationMenu::WithMenu<WidthKnob> widthKnob;
    style::MuteSoloButton muteButton { false }, soloButton { true };
    AutomationModeChip modeChip;
    juce::TextButton monoButton { "MONO" };
    style::SlotButton outputButton { "Output" };
    style::TrackStateButton armButton { style::TrackStateButton::Kind::record }, monitorButton { style::TrackStateButton::Kind::monitor };
    style::FreezeButton freezeButton; // D81: beside monitoring, as on the mixer strip
    std::vector<std::unique_ptr<juce::Component>> owned;
    std::vector<Block> blocks;
    std::vector<std::pair<juce::String, int>> headingRows;
    juce::Rectangle<int> meterArea, reductionArea;
    float reduction = 0.0f; // D140: the live gain reduction the yellow column shows
    int contentHeight = 0;
    juce::ValueTree target;
    struct LiveSend { int bus = 0; juce::Slider* level = nullptr; juce::Label* readout = nullptr; };
    std::vector<LiveSend> liveSends;
    juce::String renderedSignature, renderedName;
    bool empty = true;
    // Display ballistics only; the session supplies raw dB peaks.
    ProjectSession::MeterBallistics ballistics;
    int clipTicks = 0;
    int tick = 0;
};
}
