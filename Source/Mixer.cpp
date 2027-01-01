#include "Mixer.h"
#include "InstrumentOutputsView.h"
#include "EngineHost.h"
#include <ComposerStyleChannel.h>
#include "TrackFilter.h"
#include "TrackIcons.h"
#include "PresetList.h"
#include "PluginList.h"
#include "MenuAnchor.h"
#include "MonitorButtonState.h"
#include "PinnedMacros.h"
#include "AutomationControls.h"
#include "EqCurveView.h"

namespace composer
{
namespace
{
using Parameter = ProjectSession::ChannelParameter;
using channelText::dbText;
using channelText::panText;
using channelText::widthText;

// UI10.4 spacing (approved board): 8 px above the first section, 5 px sides, 3 px between the rows of a
// group and 12 px between groups; never a rule between them.
constexpr int gutter = 5, row = 20, rowGap = 3, topGap = 8, sectionGap = style::metrics::sectionGap, nameHeight = 38, barHeight = 20,
    hiddenGlyphRoom = 20; // the crossed-out eye before a hidden channel's name
constexpr int knobHeight = 34, faderMinimum = 210, valueHeight = 16, panRowHeight = knobHeight + valueHeight + sectionGap,
    muteSoloHeight = 22, outputHeight = 24, iconSize = 20, iconRowHeight = 28;
// D62: the automation mode chip, under the inserts and sends, above pan; never scrolled away.
constexpr int modeRowHeight = row + sectionGap;
constexpr int powerWidth = 16, sendKnobWidth = 20, tapWidth = 12, sendPowerWidth = 14;

style::ChannelRole paintRole(ProjectSession::TrackRole role)
{
    // The dock's restrained role accents; a track stays neutral (its colour tints only the name box).
    if (role == ProjectSession::TrackRole::fx) return style::ChannelRole::fxReturn;
    if (role == ProjectSession::TrackRole::bus) return style::ChannelRole::bus;
    if (role == ProjectSession::TrackRole::master) return style::ChannelRole::master;
    return style::ChannelRole::track;
}

int trackIndex(const ProjectSession& session, const juce::ValueTree& identity)
{
    for (int i = 0; i < session.trackNames().size(); ++i)
        if (session.trackIdentity(i) == identity) return i;
    return -1;
}

// Double-click and Option-click are resets: absolute, never a relative gang move.
template <typename Base>
struct Resettable : Base
{
    using Base::Base;
    bool resetting = false;
    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        const juce::ScopedValueSetter<bool> scope(resetting, true);
        Base::mouseDoubleClick(e);
    }
    void mouseDown(const juce::MouseEvent& e) override
    {
        const juce::ScopedValueSetter<bool> scope(resetting, e.mods.isAltDown());
        Base::mouseDown(e);
    }
};
// D61: a right click opens the control's automation menu instead of starting a drag.
using ResetSlider = Resettable<automationMenu::WithMenu<juce::Slider>>;
using ResetWidth = Resettable<automationMenu::WithMenu<ChannelStrip::WidthKnob>>;
}

//==============================================================================
// One 92-pixel strip. Sections share their heights with every other strip so the rows align.
class Mixer::Strip final : public juce::Component
{
public:
    Strip(Mixer& m, juce::ValueTree identity, juce::StringArray chain)
        : mixer(m), session(m.session), track(std::move(identity)), folders(std::move(chain))
    {
        setWantsKeyboardFocus(false);
        if (!track.isValid())
        {
            setTitle("Collapsed folder " + session.folder(folders[folders.size() - 1]).name);
            return;
        }
        role = session.role(track);
        setTitle("Mixer strip " + session.trackName(track));
        addAndMakeVisible(sections);
        // D139: the EQ curve heads the Inserts section, across the strip's full width.
        eqCurve.setTrack(track);
        eqCurve.onOpen = [this](int slot) { ask(mixer.onEffectOpen, slot); };
        sections.addChildComponent(eqCurve);
        sections.setInterceptsMouseClicks(false, true);
        name.setShortenedLines(2);
        name.setInterceptsMouseClicks(false, false);
        name.setTitle("Channel name");
        name.onEditorShow = [this]
        {
            if (auto* editor = name.getCurrentTextEditor()) { editor->setJustification(juce::Justification::centred); editor->addKeyListener(&tabKeys); }
        };
        name.onTextChange = [this]
        {
            const auto result = session.renameTrack(track, name.getText().trim());
            if (result.failed()) name.setText(session.trackName(track), juce::dontSendNotification);
            report(result);
            mixer.changed();
        };
        addAndMakeVisible(name);
        for (auto* label : { &faderValue, &panValue, &widthValue, &trimValue })
        {
            style::configureChannelValue(*label, label == &faderValue);
            label->setInterceptsMouseClicks(false, false);
        }
        fader.setSliderStyle(juce::Slider::LinearVertical);
        fader.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        fader.setRange(ProjectSession::faderMinimumDb, ProjectSession::faderMaximumDb, 0.1);
        fader.setSkewFactorFromMidPoint(-18.0);
        bind(fader, Parameter::gain, "Channel fader", 0.0);
        // Routing channels carry their role colour on the cap, like the arrangement badge.
        if (!trackRole::usesTrackColour(role)) fader.setColour(juce::Slider::thumbColourId, roleColour(role));
        for (auto* knob : { &pan, &trim })
        {
            knob->setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            knob->setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        }
        pan.setRange(-1.0, 1.0, 0.01);
        bind(pan, Parameter::pan, "Channel pan", 0.0);
        trim.setRange(ProjectSession::trimMinimumDb, ProjectSession::trimMaximumDb, 0.1);
        bind(trim, Parameter::trim, "Input trim", 0.0);
        bind(width, Parameter::width, "Stereo width", 1.0);
        fader.setTitle("Fader"); pan.setTitle("Pan"); trim.setTitle("Input trim"); width.setTitle("Stereo width");
        fader.onAutomationMenu = [this] { automationMenuFor("channel/volume", fader); };
        pan.onAutomationMenu = [this] { automationMenuFor("channel/pan", pan); };
        width.onAutomationMenu = [this] { automationMenuFor("channel/width", width); };
        fader.setTooltip("Fader. Moves every selected strip by the same dB. Double-click or Option-click resets to 0 dB.");
        pan.setTooltip("Pan. Moves every selected strip relatively. Double-click or Option-click centres.");
        trim.setTooltip("Input trim. Double-click or Option-click resets to 0 dB.");
        width.setTooltip("Stereo width. Double-click or Option-click resets to 100%.");
        mute.setTitle("Mute"); solo.setTitle("Solo");
        for (auto* button : { &mute, &solo })
        {
            auto* state = button;
            button->onClick = [this, state]
            {
                const bool isSolo = state == &solo;
                report(session.setTrackState(targets(std::nullopt), isSolo, state->getToggleState()));
                mixer.changed();
            };
        }
        // D81: the freeze button, on strips of tracks that hold parts. resized() gives it the parent of its row.
        freeze.setTitle("Freeze");
        freeze.setWantsKeyboardFocus(false);
        freeze.onClick = [this] { if (mixer.onTrackCommand) mixer.onTrackCommand(command::toggleFreeze, track); mixer.changed(); };
        addChildComponent(freeze);
        // D83: the disable button leads the row on every strip but the master's.
        disable.setTitle("Disable");
        disable.setWantsKeyboardFocus(false);
        disable.onClick = [this] { if (mixer.onTrackCommand) mixer.onTrackCommand(command::toggleTrackEnabled, track); mixer.changed(); };
        addChildComponent(disable);
        arm.setTitle("Arm"); monitor.setTitle("Monitor");
        arm.setClickingTogglesState(false);
        monitor.setClickingTogglesState(false);
        arm.onClick = [this]
        {
            if (session.isRecording()) return;
            report(session.toggleRecordArm(track));
            mixer.changed();
        };
        monitor.onClick = [this]
        {
            if (session.isRecording()) return;
            if (trackKind::isAudio(track)) { if (mixer.onTrackCommand) mixer.onTrackCommand(command::trackAudioMonitor, track); mixer.changed(); return; }
            // D67: the clicked strip's next state (Auto -> On -> Off) applies to every selected strip.
            const auto mode = session.monitorMode(track);
            const auto next = mode == ProjectSession::MonitorMode::automatic ? ProjectSession::MonitorMode::on
                : mode == ProjectSession::MonitorMode::on ? ProjectSession::MonitorMode::off : ProjectSession::MonitorMode::automatic;
            for (const auto& target : targets(std::nullopt))
                if (trackKind::isMidi(target)) session.setMonitorMode(next, target);
            mixer.changed();
        };
        // D59.2: beside M/S, never scrolled away: opens and closes the macro column.
        macros.setButtonText(juce::String::fromUTF8("◆"));
        macros.setClickingTogglesState(false);
        macros.setWantsKeyboardFocus(false);
        macros.setMouseClickGrabsKeyboardFocus(false);
        macros.onClick = [this] { mixer.toggleMacroColumn(track); };
        addChildComponent(macros);
        modeChip.setWantsKeyboardFocus(false);
        modeChip.onClick = [this] { if (mixer.onAutomationModeMenu) mixer.onAutomationModeMenu(track, modeChip); };
        addAndMakeVisible(modeChip);
        output.setTitle("Output destination");
        output.onClick = [this] { ask(mixer.onOutputMenu); };
        menuAnchor::mark(output, "output");
        for (auto* component : std::initializer_list<juce::Component*> { &fader, &faderValue, &mute, &solo, &output, &pan, &panValue, &width, &widthValue })
        {
            component->setWantsKeyboardFocus(false);
            component->setMouseClickGrabsKeyboardFocus(false);
            addAndMakeVisible(component);
        }
        for (auto* component : std::initializer_list<juce::Component*> { &trim, &trimValue, &arm, &monitor })
        {
            component->setWantsKeyboardFocus(false);
            component->setMouseClickGrabsKeyboardFocus(false);
            sections.addAndMakeVisible(component);
        }
        build();
    }

    // D150: an output channel whose instrument has no such output, in words; empty for every other strip.
    juce::String missingText(const juce::String& before) const
    {
        return missing.isEmpty() ? juce::String() : before + "This instrument has n" + missing.substring(1) + ". The channel is silent";
    }
    // Rebuilds the slot buttons when names change; values are synced every refresh.
    void build()
    {
        if (!track.isValid() || dragging) return;
        const auto signature = contentSignature();
        if (signature == builtSignature) { sync(); return; }
        builtSignature = signature;
        owned.clear();
        inputRows.clear(); insertRows.clear(); sendRows.clear(); sendSides.clear(); sendValues.clear(); liveSends.clear();
        const bool hybrid = trackRole::acceptsClips(role);
        missing = session.missingOutput(track);
        name.setText(session.trackName(track), juce::dontSendNotification);
        // D101: only a search shows a D54-hidden channel; its name is dimmed.
        if (session.trackHidden(track)) name.setColour(juce::Label::textColourId, palette::secondary);
        else name.removeColour(juce::Label::textColourId);
        name.setBorderSize({ 0, session.trackHidden(track) ? hiddenGlyphRoom : 4, 0, 4 });
        name.setTooltip(session.trackName(track) + (role == ProjectSession::TrackRole::hybrid ? juce::String()
            : role == ProjectSession::TrackRole::output ? " (output of " + session.trackName(session.outputInstrument(track)) + ")"
            : " (" + trackRole::label(role) + ")") + missingText(". ") + ". Double-click to rename, right-click for the track menu, drag to reorder.");
        if (role != ProjectSession::TrackRole::master)
        {
            if (hybrid)
            {
                // D100: one input per track, of its kind.
                if (trackKind::isAudio(track))
                    inputRows.push_back(&button("Audio: " + session.audioInputName(track), "Choose the audio input",
                                                [this] { ask(mixer.onInputMenu); }));
                else
                {
                    juce::String midi = "None";
                    if (const auto id = session.midiInputID(track); id.isNotEmpty())
                    {
                        midi = "Unavailable";
                        for (const auto& device : session.midiInputs()) if (device.identifier == id) midi = device.name;
                    }
                    inputRows.push_back(&button("MIDI: " + midi, "Choose the MIDI input", [this] { ask(mixer.onInputMenu); }));
                }
                for (auto* row : inputRows) menuAnchor::mark(*row, "input");
            }
            else if (role == ProjectSession::TrackRole::output)
            {
                const auto owner = session.outputInstrument(track);
                auto& source = button(session.outputSource(track), missing.isNotEmpty() ? missingText({})
                    : "Output " + session.outputSource(track) + " of the instrument on " + session.trackName(owner), [] {});
                source.setEnabled(false);
                inputRows.push_back(&source);
            }
            else
            {
                auto& source = button(role == ProjectSession::TrackRole::fx ? "Aux sends" : "Track outputs",
                                      "Routing channels take no MIDI or audio input", [] {});
                source.setEnabled(false);
                inputRows.push_back(&source);
            }
        }
        // D123: an audio track's Inserts start with its ARA slot, as a MIDI track's start with its Plugin slot.
        if (trackKind::isAudio(track))
        {
            const auto ara = session.trackAra(track);
            const bool held = ara.problem.isNotEmpty();
            auto& slot = this->slot(ara.id.isEmpty() ? juce::String("+") : ara.name, ara.id.isNotEmpty() && !held, false);
            slot.setTitle(ara.id.isEmpty() ? juce::String("ARA slot: empty") : "ARA slot: " + ara.name);
            slot.setTooltip(ara.id.isEmpty() ? juce::String("ARA plugin for the whole track. Click to choose one")
                            : held ? ara.name + " " + ara.problem + ". Its parts play their original audio; their edits are kept"
                            : ara.name + " edits every part of this track. Click to open it; right-click for its menu");
            style::setQuarantineMark(slot, held);
            style::setAraTag(slot, ara.id.isEmpty() ? style::AraTag::empty : style::AraTag::loaded);
            slot.onClick = [this, empty = ara.id.isEmpty()] { ask(empty ? mixer.onAraMenu : mixer.onAraSlot); };
            slot.onMenu = [this] { ask(mixer.onAraMenu); };
            menuAnchor::mark(slot, "ara");
            insertRows.push_back({ &slot, nullptr });
        }
        // D100: the Plugin slot belongs to MIDI tracks; an audio track's inserts start at the first slot.
        if (trackKind::isMidi(track))
        {
            const auto instrument = session.instrumentName(track);
            const bool loaded = instrument != "None";
            // D88: a quarantined plugin keeps a field body under the danger mark; its power is unavailable.
            const auto quarantine = session.slotQuarantine(-1, track);
            const bool held = quarantine.isNotEmpty();
            auto& slot = this->slot(loaded ? instrument : juce::String("Instrument..."),
                                    loaded && !session.instrumentBypassed(track) && !held, session.instrumentBypassed(track) && !held);
            style::setQuarantineMark(slot, held);
            if (held) slot.setTooltip(ProjectSession::quarantineMessage(instrument, quarantine));
            slot.onClick = [this, loaded] { if (loaded) ask(mixer.onEffectOpen, -1); else if (mixer.onInstrumentPick) ask(mixer.onInstrumentPick); else ask(mixer.onInstrumentMenu); };
            slot.onMenu = [this] { ask(mixer.onInstrumentMenu); };
            menuAnchor::mark(slot, "instrument");
            auto& toggle = power("FX 1 instrument power", loaded && !session.instrumentBypassed(track) && !held);
            toggle.setEnabled(loaded && !held);
            toggle.onClick = [this] { ask(mixer.onInstrumentBypass); };
            insertRows.push_back({ &slot, &toggle });
        }
        const auto effects = session.effectNames(track);
        for (int i = 0; i < effects.size(); ++i)
        {
            const bool bypassed = session.effectBypassed(i, track);
            const auto quarantine = session.slotQuarantine(i, track);
            const bool held = quarantine.isNotEmpty();
            auto& slot = this->slot(effects[i], !bypassed && !held, bypassed && !held);
            style::setQuarantineMark(slot, held);
            if (held) slot.setTooltip(ProjectSession::quarantineMessage(effects[i], quarantine));
            // D58: an insert that hears a sidechain is outlined and names its sources.
            if (const auto heard = session.effectSidechainSources(i, track); !heard.isEmpty())
            {
                style::setSidechainOutline(slot, true);
                slot.setTooltip(effects[i] + ". Sidechain from " + heard.joinIntoString(", ") + ". Click to open, right-click for its menu.");
            }
            slot.onClick = [this, i] { ask(mixer.onEffectOpen, i); };
            slot.onMenu = [this, i] { ask(mixer.onEffectMenu, i); };
            // Drag moves the insert to another slot of any strip; Cmd-drag copies it.
            slot.onDragOut = [this, i, live = &slot] { mixer.startInsertDrag(track, i, *live); };
            menuAnchor::mark(slot, "effect:" + juce::String(i));
            auto& toggle = power("Insert " + juce::String(i + 1) + " power", !bypassed && !held);
            toggle.setEnabled(!held);
            toggle.onClick = [this, i] { ask(mixer.onEffectBypass, i); };
            insertRows.push_back({ &slot, &toggle });
        }
        insertRows.push_back({ &button("+", "Add an audio effect", [this] { ask(mixer.onEffectMenu, -1); }), nullptr });
        menuAnchor::mark(*insertRows.back().first, "effect:-1");
        if (trackRole::acceptsSends(role))
            for (const auto& bus : session.fxBuses())
            {
                const auto existing = session.sends(track);
                const auto send = std::find_if(existing.begin(), existing.end(), [&](const auto& s) { return s.bus == bus.bus; });
                const int aux = bus.bus;
                // Only assigned sends get a slot; the "+" below creates the others.
                if (send == existing.end()) continue;
                auto& slot = this->slot(bus.name, send->enabled, !send->enabled);
                slot.onClick = slot.onMenu = [this] { ask(mixer.onSendsMenu); };
                menuAnchor::mark(slot, "sends");
                auto knob = std::make_unique<ResetSlider>(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox);
                auto& level = *knob;
                level.onAutomationMenu = [this, aux, live = &level] { automationMenuFor(session.sendAutomationKey(track, aux), *live); };
                level.setRange(-60.0, 24.0, 0.1);
                level.setValue(send->levelDb, juce::dontSendNotification);
                level.setDoubleClickReturnValue(true, 0.0, juce::ModifierKeys::altModifier);
                level.setScrollWheelEnabled(false);
                level.setTitle("Send level to " + bus.name);
                level.setTooltip("Send to " + bus.name + ": " + dbText(send->levelDb, -60.0));
                level.textFromValueFunction = [](double value) { return dbText(value, -60.0); };
                auto valueLabel = std::make_unique<juce::Label>();
                auto& readout = *valueLabel;
                readout.setFont(style::font(style::metrics::small));
                readout.setColour(juce::Label::textColourId, palette::secondary);
                readout.setJustificationType(juce::Justification::centredLeft);
                readout.setInterceptsMouseClicks(false, false);
                readout.setText(dbText(send->levelDb, -60.0), juce::dontSendNotification);
                sections.addAndMakeVisible(readout);
                level.onDragStart = [this] { dragging = true; session.beginChannelGesture("Send level"); };
                level.onDragEnd = [this] { dragging = false; session.endChannelGesture(); mixer.changed(); };
                level.onValueChange = [this, aux, knob = &level, label = &readout]
                {
                    const auto current = session.sends(track);
                    for (const auto& s : current)
                        if (s.bus == aux) report(session.setSend(track, aux, s.enabled, knob->getValue(), s.preFader));
                    knob->setTooltip(dbText(knob->getValue(), -60.0));
                    label->setText(dbText(knob->getValue(), -60.0), juce::dontSendNotification);
                    if (mixer.onLiveChanged) mixer.onLiveChanged();
                };
                liveSends.push_back({ aux, &level, &readout });
                level.setWantsKeyboardFocus(false);
                sections.addAndMakeVisible(level);
                auto tapButton = std::make_unique<style::TapButton>("Send to " + bus.name + " placement");
                auto& tap = *tapButton;
                tap.setPreFader(send->preFader);
                tap.onClick = [this, aux]
                {
                    for (const auto& s : session.sends(track))
                        if (s.bus == aux) report(session.setSend(track, aux, s.enabled, s.levelDb, !s.preFader));
                    mixer.changed();
                };
                sections.addAndMakeVisible(tap);
                // A send is bypassed like an insert, with the same power glyph.
                auto& toggle = power("Send to " + bus.name + " power", send->enabled);
                toggle.onClick = [this, aux]
                {
                    for (const auto& s : session.sends(track))
                        if (s.bus == aux) report(session.setSend(track, aux, !s.enabled, s.levelDb, s.preFader));
                    mixer.changed();
                };
                sendRows.push_back({ &slot, &level });
                sendSides.push_back({ &tap, &toggle });
                sendValues.push_back(&readout);
                owned.push_back(std::move(knob));
                owned.push_back(std::move(tapButton));
                owned.push_back(std::move(valueLabel));
            }
        // Always a slot to add a send, even before any FX return exists: the menu can create one.
        if (trackRole::acceptsSends(role))
        {
            // The empty send keeps its upper row too, disabled, so sends read apart from inserts.
            auto knob = std::make_unique<ResetSlider>(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox);
            knob->setRange(-60.0, 24.0, 0.1);
            knob->setValue(0.0, juce::dontSendNotification);
            knob->setEnabled(false);
            knob->setWantsKeyboardFocus(false);
            sections.addAndMakeVisible(*knob);
            auto tapButton = std::make_unique<style::TapButton>("Empty send placement");
            tapButton->setEnabled(false);
            sections.addAndMakeVisible(*tapButton);
            auto valueLabel = std::make_unique<juce::Label>();
            valueLabel->setFont(style::font(style::metrics::small));
            valueLabel->setColour(juce::Label::textColourId, palette::secondary.withMultipliedAlpha(0.5f));
            valueLabel->setJustificationType(juce::Justification::centredLeft);
            valueLabel->setInterceptsMouseClicks(false, false);
            valueLabel->setText(dbText(0.0, -60.0), juce::dontSendNotification);
            sections.addAndMakeVisible(*valueLabel);
            sendRows.push_back({ &button("+", "Sends: send to an FX or bus track, or create one", [this] { ask(mixer.onSendsMenu); }), knob.get() });
            menuAnchor::mark(*sendRows.back().first, "sends");
            sendSides.push_back({ tapButton.get(), nullptr });
            sendValues.push_back(valueLabel.get());
            owned.push_back(std::move(knob));
            owned.push_back(std::move(tapButton));
            owned.push_back(std::move(valueLabel));
        }
        sync();
        resized();
    }

    void sync()
    {
        if (!track.isValid() || dragging) return;
        const bool master = role == ProjectSession::TrackRole::master;
        const bool hybrid = trackRole::acceptsClips(role);
        fader.setValue(session.trackGainDb(track), juce::dontSendNotification);
        pan.setValue(session.trackPan(track), juce::dontSendNotification);
        trim.setValue(session.inputTrimDb(track), juce::dontSendNotification);
        width.setValue(session.trackWidth(track), juce::dontSendNotification);
        updateReadouts();
        mute.setToggleState(session.trackMuted(track), juce::dontSendNotification);
        solo.setToggleState(session.trackSoloed(track), juce::dontSendNotification);
        solo.setVisible(!master);
        const bool open = mixer.macroColumnOpen(track);
        macros.setVisible(session.hasPinnedMacros(track));
        macros.setToggleState(open, juce::dontSendNotification);
        macros.setTitle(juce::String::fromUTF8(open ? "Macros ◂" : "Macros ▸"));
        macros.setTooltip(open ? "Close the macro column" : "Open the macro column beside this strip");
        trim.setVisible(!master); trimValue.setVisible(!master);
        width.setVisible(!master); widthValue.setVisible(!master);
        arm.setVisible(hybrid); monitor.setVisible(hybrid);
        const bool recording = session.recordingOn(track);
        const bool audioTrack = trackKind::isAudio(track);
        arm.setCapturing(recording);
        arm.setToggleState(session.recordArmed(track) || recording, juce::dontSendNotification);
        if (audioTrack)
        {
            // D100: an audio track's monitor is its audio input monitoring; it records no MIDI.
            monitor.setToggleState(session.audioMonitoring(track), juce::dontSendNotification);
            monitor.setMonitorMark(style::TrackStateButton::MonitorMark::manual);
            monitor.setTooltip("Audio Monitoring: " + juce::String(session.audioMonitoring(track) ? "On" : "Off"));
            arm.setTooltip(recording ? "Recording" : session.recordArmed(track) ? juce::String::fromUTF8("Armed — disarm recording") : "Arm recording");
            if (session.engineHost().recordingLatency().uncalibratedBuffer()) // D137
                arm.setTooltip(arm.getTooltip() + "\nRecording latency not calibrated for this buffer");
        }
        else monitor.setTooltip(showMonitorState(monitor, session, track));
        const bool frozen = session.trackFrozen(track);
        const bool disabled = session.trackDisabled(track);
        arm.setEnabled(!session.isRecording() && !frozen && !disabled); // D81, D83: neither arms nor monitors
        monitor.setEnabled(!session.isRecording() && !frozen && !disabled);
        const bool isOutput = role == ProjectSession::TrackRole::output; // disabled with its instrument, never alone
        if (const bool wanted = !master && !isOutput; disable.isVisible() != wanted) { disable.setVisible(wanted); resized(); }
        if (!master && !isOutput)
        {
            const auto by = session.disablingFolder(track);
            const auto refusal = session.disableRefusal(track);
            disable.setToggleState(disabled && by.isEmpty(), juce::dontSendNotification);
            disable.setByFolder(by.isNotEmpty());
            disable.setEnabled(refusal.isEmpty());
            disable.setTooltip(by.isNotEmpty() ? "Disabled by folder " + session.folder(by).name
                             : refusal.isNotEmpty() ? refusal.trimCharactersAtEnd(".") : disabled ? "Enable track" : "Disable track");
        }
        // A disabled strip is dimmed; its controls stay editable.
        for (auto* c : std::initializer_list<juce::Component*> { &fader, &pan, &trim, &width, &faderValue, &panValue, &trimValue, &widthValue, &output, &modeChip, &name })
            c->setAlpha(disabled || (missing.isNotEmpty() && c != &output && c != &modeChip && c != &name) ? 0.45f : 1.0f);
        if (freeze.isVisible() != (hybrid || isOutput)) { freeze.setVisible(hybrid || isOutput); resized(); }
        if (hybrid || isOutput)
        {
            const bool stale = frozen && session.freezeStale(track);
            const auto refusal = frozen ? juce::String() : session.freezeRefusal(track);
            freeze.setToggleState(frozen, juce::dontSendNotification);
            freeze.setStale(stale);
            freeze.setEnabled(frozen || refusal.isEmpty());
            freeze.setTooltip(stale ? "Freeze is out of date" : frozen ? "Unfreeze track" : refusal.isEmpty() ? "Freeze track" : refusal);
        }
        output.setButtonText(session.audioOutputName(track));
        output.setTooltip("Output: " + session.audioOutputName(track));
        syncMode();
        repaint();
    }
    void syncValues()
    {
        if (!track.isValid() || dragging) return;
        fader.setValue(session.trackGainDb(track), juce::dontSendNotification);
        pan.setValue(session.trackPan(track), juce::dontSendNotification);
        trim.setValue(session.inputTrimDb(track), juce::dontSendNotification);
        width.setValue(session.trackWidth(track), juce::dontSendNotification);
        updateReadouts();
        const auto current = session.sends(track);
        for (const auto& entry : liveSends)
            for (const auto& s : current)
                if (s.bus == entry.aux)
                {
                    entry.level->setValue(s.levelDb, juce::dontSendNotification);
                    entry.readout->setText(dbText(s.levelDb, -60.0), juce::dontSendNotification);
                    break;
                }
    }

    void syncMode()
    {
        if (!track.isValid()) return;
        modeChip.show(session.automationMode(track), session.automationWriting(track), session.automationRead(),
                      mixer.commandShortcut ? mixer.commandShortcut(command::automationModeCycle) : juce::String());
    }

    juce::String contentSignature() const
    {
        juce::String signature = session.trackName(track) + "|" + session.instrumentName(track)
            + (session.instrumentBypassed(track) ? "b" : "") + "|q" + session.slotQuarantine(-1, track) + "|" + session.midiInputID(track) + "|" + session.audioInputName(track)
            + "|ara" + session.trackAra(track).id + session.trackAra(track).problem // D123
            + (role == ProjectSession::TrackRole::output ? "|out" + session.outputSource(track) + "|" + session.trackName(session.outputInstrument(track)) : juce::String()); // D150
        const auto effects = session.effectNames(track);
        for (int i = 0; i < effects.size(); ++i)
            signature += "|fx" + effects[i] + (session.effectBypassed(i, track) ? "b" : "") + "|q" + session.slotQuarantine(i, track)
                       + "|sc" + session.effectSidechainSources(i, track).joinIntoString(",");
        for (const auto& bus : session.fxBuses()) signature += "|bus" + juce::String(bus.bus) + bus.name;
        for (const auto& send : session.sends(track))
            signature += "|s" + juce::String(send.bus) + juce::String(send.levelDb, 1) + (send.enabled ? "1" : "0") + (send.preFader ? "p" : "");
        return signature;
    }

    bool freezable() const { return trackRole::acceptsClips(role) || role == ProjectSession::TrackRole::output; }
    int insertCount() const { return static_cast<int>(insertRows.size()); }
    // In rows: every send, the empty "+" one included, takes two (controls above, slot below).
    int sendCount() const { return static_cast<int>(sendRows.size()) * 2; }

    // Shared row heights from the mixer, so every strip's sections line up.
    // D149: `icons` keeps the icon row above every name, so the faders stay aligned.
    struct Metrics { int sections = 0, inserts = 1, sends = 0, scroll = 0, sectionHeight = 0; bool icons = false; };
    static int sectionsHeight(const Metrics& m)
    {
        const auto rows = [](int count) { return count * (row + rowGap) - rowGap + sectionGap; };
        int height = 0;
        // UI10.4: TRACK (arm, monitor) opens the strip, then the signal chain.
        if (m.sections & ProjectSession::mixerRecord) height += rows(1);
        if (m.sections & ProjectSession::mixerInput) height += rows(2);
        if (m.sections & ProjectSession::mixerTrim) height += knobHeight + valueHeight + sectionGap;
        if (m.sections & ProjectSession::mixerInserts) height += EqCurveView::height + rowGap + rows(m.inserts);
        if (m.sections & ProjectSession::mixerSends) height += rows(juce::jmax(2, m.sends));
        return height;
    }
    static int bottomMinimum(const Metrics& m)
    {
        return modeRowHeight + panRowHeight + faderMinimum + valueHeight + muteSoloHeight + 6
             + ((m.sections & ProjectSession::mixerOutput) ? outputHeight + sectionGap : sectionGap) + nameHeight + 6;
    }
    void setMetrics(const Metrics& m) { metrics = m; resized(); }

    void resized() override
    {
        if (!track.isValid()) return;
        const int w = getWidth() - gutter * 2;
        const int x = gutter;
        sections.setBounds(0, topGap, getWidth(), metrics.sectionHeight);
        const auto show = [&](int section) { return (metrics.sections & section) != 0; };
        int y = -metrics.scroll;
        // Beside monitoring it scrolls and clips with the sections; among M and S it belongs to the fixed bottom.
        auto& freezeParent = show(ProjectSession::mixerRecord) ? sections : static_cast<juce::Component&>(*this);
        if (freeze.getParentComponent() != &freezeParent) freezeParent.addChildComponent(freeze);
        const auto rowsFor = [&](auto& list, int count, auto place)
        {
            for (int i = 0; i < count; ++i)
            {
                if (i < static_cast<int>(list.size())) place(list[static_cast<size_t>(i)], y);
                y += row + rowGap;
            }
            y += sectionGap - rowGap;
        };
        const auto hide = [](std::initializer_list<juce::Component*> list) { for (auto* c : list) c->setBounds({}); };
        // UI10.4: TRACK (arm, monitor) opens the strip, as in the inspector.
        if (show(ProjectSession::mixerRecord))
        {
            arm.setBounds(x, y, row + 2, row);
            monitor.setBounds(x + row + 6, y, row + 2, row);
            // D81: freeze sits beside monitoring, where the row has room, on part tracks.
            if (freezable()) freeze.setBounds(x + 2 * (row + 6), y, row + 2, row);
            y += row + sectionGap;
        }
        else hide({ &arm, &monitor });
        for (auto* c : inputRows) c->setVisible(show(ProjectSession::mixerInput));
        if (show(ProjectSession::mixerInput))
            rowsFor(inputRows, 2, [&](juce::Component* c, int top) { c->setBounds(x, top, w, row); });
        if (show(ProjectSession::mixerTrim))
        {
            trim.setBounds(x + (w - knobHeight) / 2, y, knobHeight, knobHeight);
            trimValue.setBounds(x, y + knobHeight, w, valueHeight);
            y += knobHeight + valueHeight + sectionGap;
        }
        else hide({ &trim, &trimValue });
        const auto pair = [&](const std::pair<juce::Component*, juce::Component*>& p, int top, int side)
        {
            p.first->setBounds(x, top, p.second != nullptr ? w - side - 2 : w, row);
            if (p.second != nullptr) p.second->setBounds(x + w - side, top, side, row);
        };
        for (auto& p : insertRows) for (auto* c : { p.first, p.second }) if (c) c->setVisible(show(ProjectSession::mixerInserts));
        eqCurve.setVisible(show(ProjectSession::mixerInserts));
        if (show(ProjectSession::mixerInserts))
        {
            eqCurve.setBounds(0, y, getWidth(), EqCurveView::height);
            y += EqCurveView::height + rowGap;
            rowsFor(insertRows, metrics.inserts, [&](const auto& p, int top) { pair(p, top, powerWidth); });
        }
        for (auto& p : sendRows) for (auto* c : { p.first, p.second }) if (c) c->setVisible(show(ProjectSession::mixerSends));
        for (auto& p : sendSides) for (auto* c : { p.first, p.second }) if (c) c->setVisible(show(ProjectSession::mixerSends));
        for (auto* c : sendValues) if (c) c->setVisible(show(ProjectSession::mixerSends));
        if (show(ProjectSession::mixerSends))
        {
            // Two rows per send so the name keeps the full width: pre/post glyph, knob and level
            // above; slot and power below. The empty "+" send has no power and spans the strip.
            const int end = y + juce::jmax(2, metrics.sends) * (row + rowGap) - rowGap + sectionGap;
            for (size_t i = 0; i < sendRows.size(); ++i)
            {
                const auto& p = sendRows[i];
                const auto& side = sendSides[i];
                side.first->setBounds(x, y, tapWidth, row);
                p.second->setBounds(x + tapWidth + 2, y, sendKnobWidth, row);
                const int valueX = p.second->getRight() + 2;
                sendValues[i]->setBounds(valueX, y, x + w - valueX, row);
                y += row + rowGap;
                if (side.second != nullptr) side.second->setBounds(x + w - sendPowerWidth, y, sendPowerWidth, row);
                p.first->setBounds(x, y, side.second != nullptr ? w - sendPowerWidth - 2 : w, row);
                y += row + rowGap;
            }
            y = end;
        }
        // Fixed bottom, never scrolled: pan beside width (shrinking together when the strip is narrow;
        // the master has no width), then M/S, fader, readout, output and name.
        y = topGap + metrics.sectionHeight;
        modeChip.setBounds(x, y, w, row);
        y += modeRowHeight;
        const int half = (w - 4) / 2, knob = juce::jmin(knobHeight, half);
        if (role == ProjectSession::TrackRole::master)
        {
            pan.setBounds(x + (w - knob) / 2, y, knob, knob);
            panValue.setBounds(x, y + knobHeight, w, valueHeight);
        }
        else
        {
            pan.setBounds(x + (half - knob) / 2, y, knob, knob);
            panValue.setBounds(x, y + knobHeight, half, valueHeight);
            width.setBounds(x + half + 4 + (half - knob) / 2, y, knob, knob);
            widthValue.setBounds(x + half + 4, y + knobHeight, half, valueHeight);
        }

        // The fixed bottom (UI10.4, as the inspector): the fader with its scale and meter, the dB
        // readout, M/S, then the output and the name in its colour box.
        auto bottom = getLocalBounds().withTop(topGap + metrics.sectionHeight + modeRowHeight + panRowHeight)
                          .withTrimmedBottom(6).withTrimmedLeft(x).withWidth(w);
        name.setBounds(bottom.removeFromBottom(nameHeight).withTrimmedTop(2));
        // The fader gives up the row: the strip's smallest height does not change.
        iconArea = metrics.icons ? bottom.removeFromBottom(iconRowHeight).withSizeKeepingCentre(iconSize, iconSize) : juce::Rectangle<int>();
        output.setVisible(show(ProjectSession::mixerOutput));
        if (show(ProjectSession::mixerOutput)) output.setBounds(bottom.removeFromBottom(outputHeight).withTrimmedBottom(2));
        bottom.removeFromBottom(sectionGap);
        auto states = bottom.removeFromBottom(muteSoloHeight);
        bottom.removeFromBottom(6);
        if (macros.isVisible())
        {
            macros.setBounds(states.removeFromRight(22));
            states.removeFromRight(4);
        }
        if (role == ProjectSession::TrackRole::master) mute.setBounds(states);
        else
        {
            // D83, D81: disable, M, S in thirds; freeze joins them in quarters on a part track only when the
            // TRACK row (where it sits beside monitoring) is hidden.
            // D150: an output channel has no disable button.
            const bool clips = freezable() && !show(ProjectSession::mixerRecord), power = role != ProjectSession::TrackRole::output;
            const int count = 2 + (clips ? 1 : 0) + (power ? 1 : 0);
            const int each = (states.getWidth() - 2 * (count - 1)) / count;
            if (power)
            {
                disable.setBounds(states.removeFromLeft(each));
                states.removeFromLeft(2);
            }
            if (clips)
            {
                freeze.setBounds(states.removeFromLeft(each));
                states.removeFromLeft(2);
            }
            mute.setBounds(states.removeFromLeft((states.getWidth() - 2) / 2)); solo.setBounds(states.withTrimmedLeft(2));
        }
        faderValue.setBounds(bottom.removeFromBottom(valueHeight));
        bottom.removeFromBottom(2);
        fader.setBounds(bottom.removeFromLeft(style::faderWidth));
        // The meter spans exactly the fader's travel (the cap's inset), so one scale reads both.
        const int inset = getLookAndFeel().getSliderThumbRadius(fader);
        // D140: the gain-reduction column, right of the meter, always there.
        reductionArea = bottom.removeFromRight(style::reductionWidth).withTrimmedTop(inset).withTrimmedBottom(inset);
        bottom.removeFromRight(style::reductionGap);
        meterArea = bottom.removeFromRight(style::meterWidth).withTrimmedTop(inset).withTrimmedBottom(inset);
    }

    void paint(juce::Graphics& g) override
    {
        const bool selected = track.isValid() && std::find(session.selectedTrackIdentities().begin(),
            session.selectedTrackIdentities().end(), track) != session.selectedTrackIdentities().end();
        // The strip surface stays neutral; a track colour only tints the name box below.
        const auto colour = track.isValid() ? channelColour(session, track) : std::nullopt;
        style::paintChannelBackground(g, getLocalBounds(), paintRole(role),
                                      juce::Colours::transparentBlack, selected);
        if (!track.isValid())
        {
            g.setColour(palette::secondary);
            g.setFont(style::font(style::metrics::small));
            g.drawFittedText("Collapsed", getLocalBounds().reduced(6), juce::Justification::centred, 2);
            return;
        }
        // D149: the track's icon, or its kind glyph; FX returns, buses and the master leave the row empty.
        if (!iconArea.isEmpty() && role == ProjectSession::TrackRole::hybrid
            && !style::drawTrackIcon(g, trackIcons::read(track), iconArea.toFloat(), palette::secondary))
            style::drawIcon(g, trackKind::isAudio(track) ? style::Icon::trackAudio : style::Icon::trackMidi,
                            iconArea.toFloat().reduced(1.0f), palette::secondary);
        if (!iconArea.isEmpty() && role == ProjectSession::TrackRole::output) // D150
            style::drawIcon(g, missing.isEmpty() ? style::Icon::trackOutput : style::Icon::warning, iconArea.toFloat().reduced(1.0f),
                            missing.isEmpty() ? palette::secondary : palette::danger);
        // The name box carries the track colour (the arrangement's header stripe) or the role accent.
        const auto box = name.getBounds().toFloat();
        const auto boxColour = colour.value_or(!trackRole::usesTrackColour(role) ? roleColour(role) : palette::divider);
        style::paintChannelName(g, box, boxColour);
        // D101: the search's match is washed behind the name; a D54-hidden channel shown by the search
        // carries the crossed-out eye and a dimmed name.
        const auto shown = name.shownLines();
        const auto matches = trackFilter::spans(session.trackName(track), shown, mixer.filter);
        for (int i = 0; i < shown.size(); ++i)
            style::paintMatchHighlight(g, name.getFont(), shown[i], matches[static_cast<size_t>(i)].start, matches[static_cast<size_t>(i)].length,
                                       name.lineArea(i, shown.size()) + box.getPosition(), juce::Justification::centred);
        if (session.trackHidden(track)) style::drawIcon(g, style::Icon::hidden, box.withWidth(static_cast<float>(hiddenGlyphRoom)).withSizeKeepingCentre(12.0f, 12.0f), palette::secondary);
        if (meterArea.isEmpty()) return;
        // The meter and its scale follow the fader's law over the same travel, so 0 on the cap
        // lines up with 0 on the meter.
        const auto law = [this](double db) { return ChannelStrip::faderFractionForDb(fader, db); };
        const auto toFader = [this](float fraction) { return ChannelStrip::faderFraction(fader, fraction); };
        style::paintStereoMeter(g, meterArea,
            { toFader(ballistics.peakL), toFader(ballistics.holdL), clipTicks > 0 },
            { toFader(ballistics.peakR), toFader(ballistics.holdR), clipTicks > 0 });
        ChannelStrip::paintMeterScale(g, meterArea, true, law);
        style::paintGainReduction(g, reductionArea, reduction);
    }

    void pollMeter()
    {
        if (!track.isValid() || !isShowing()) return;
        // Reader 2: the mixer never steals peaks from the inspector (0) or the header meters (1).
        const auto reading = session.trackMeter(track, 2);
        ballistics.update(reading);
        clipTicks = reading.clipped ? 30 : juce::jmax(0, clipTicks - 1);
        repaint(meterArea.expanded(2));
        if (const auto r = session.gainReductionDb(track); !juce::approximatelyEqual(r, reduction))
        {
            reduction = r;
            repaint(reductionArea.expanded(2));
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (!track.isValid()) return;
        dragStarted = false;
        if (e.mods.isPopupMenu())
        {
            mixer.select(track, false);
            if (mixer.onTrackMenu) mixer.onTrackMenu(track, e.getScreenPosition());
            return;
        }
        const auto& selection = session.selectedTrackIdentities();
        const bool selected = std::find(selection.begin(), selection.end(), track) != selection.end();
        // A press on a strip already in a multi-selection keeps the selection for a gang drag.
        if (!selected || e.mods.isShiftDown()) mixer.select(track, e.mods.isShiftDown());
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (!track.isValid() || role != ProjectSession::TrackRole::hybrid || e.mods.isPopupMenu()) return;
        if (!dragStarted && e.getDistanceFromDragStart() < 6) return;
        dragStarted = true;
        mixer.dragStrip(e.getScreenPosition());
    }
    void mouseUp(const juce::MouseEvent& e) override
    {
        if (dragStarted) mixer.dropStrip(track, e.getScreenPosition());
        dragStarted = false;
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        if (!track.isValid()) return;
        if (name.getBounds().contains(e.getPosition())) rename();
        else if (iconArea.expanded(4).contains(e.getPosition()) && role == ProjectSession::TrackRole::hybrid && mixer.onTrackIcon)
            mixer.onTrackIcon(track, localAreaToGlobal(iconArea));
    }
    bool hasTrack() const { return track.isValid(); }
    const juce::ValueTree& identity() const { return track; }
    // D94: where a plugin dropped at `screen` lands: plugin slot (-2), before insert i, or after the last (-1).
    static constexpr int instrumentSlot = -2, noDrop = -3;
    int dropSlotAt(juce::Point<int> screen) const
    {
        // The Plugin slot (MIDI) or the ARA slot (audio, D123) leads the inserts.
        const int offset = trackKind::isMidi(track) || trackKind::isAudio(track) ? 1 : 0;
        const int effects = static_cast<int>(insertRows.size()) - 1 - offset; // the last row is "+"
        for (int r = 0; r < static_cast<int>(insertRows.size()); ++r)
        {
            auto* slot = insertRows[static_cast<size_t>(r)].first;
            if (slot == nullptr || !slot->isVisible()) continue;
            const auto area = slot->getScreenBounds();
            if (screen.y < area.getY() || screen.y >= area.getBottom()) continue;
            if (r < offset) return trackKind::isMidi(track) ? instrumentSlot : (effects > 0 ? 0 : -1);
            const int i = r - offset;
            if (i >= effects) return -1;
            const int before = screen.y < area.getCentreY() ? i : i + 1;
            return before >= effects ? -1 : before;
        }
        return -1;
    }
    void setDropSlot(int slot)
    {
        if (slot == dropSlot) return;
        dropSlot = slot;
        repaint();
    }
    void paintOverChildren(juce::Graphics& g) override
    {
        if (dropSlot == noDrop || insertRows.empty()) return;
        const int offset = trackKind::isMidi(track) || trackKind::isAudio(track) ? 1 : 0;
        g.setColour(palette::accent);
        if (dropSlot == instrumentSlot && trackKind::isMidi(track))
        {
            const auto area = getLocalArea(nullptr, insertRows.front().first->getScreenBounds()).toFloat();
            g.drawRoundedRectangle(area.reduced(0.75f), 2.0f, 1.5f);
            return;
        }
        const int row = dropSlot < 0 ? static_cast<int>(insertRows.size()) - 1 : dropSlot + offset;
        if (auto* slot = insertRows[static_cast<size_t>(row)].first; slot != nullptr && slot->isVisible())
        {
            const auto area = getLocalArea(nullptr, slot->getScreenBounds());
            g.fillRect(area.getX(), area.getY() - 2, getWidth() - area.getX() - 4, 2);
        }
    }
    int dropSlot = noDrop;
    // The master keeps its fixed name.
    void rename() { if (role != ProjectSession::TrackRole::master) name.showEditor(); }
    // Commits this name, then opens the next (delta 1) or previous (-1) strip's.
    void renameNext(int delta)
    {
        const auto from = track;
        auto& owner = mixer;
        name.hideEditor(false);
        owner.renameNext(from, delta);
    }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        // Vertical wheel scrolls the sections; horizontal (or Shift) scrolls the bank.
        if (std::abs(wheel.deltaY) > std::abs(wheel.deltaX) && !e.mods.isShiftDown() && mixer.sectionScrollRange() > 0)
            mixer.sectionScroll.mouseWheelMove(e, wheel);
        else juce::Component::mouseWheelMove(e, wheel);
    }

    Mixer& mixer;
    ProjectSession& session;
    juce::ValueTree track;
    juce::StringArray folders;

private:
    friend class Mixer;
    juce::String missing; // D150: "No output 5"
    // Hold and sweep across strips to apply the same mute or solo state, as in the arrangement.
    struct SweepButton final : style::MuteSoloButton
    {
        SweepButton(Strip& s, bool solo) : style::MuteSoloButton(solo), strip(s) {}
        void mouseDown(const juce::MouseEvent& e) override
        {
            if (!e.mods.isLeftButtonDown() || e.mods.isPopupMenu()) return;
            strip.mixer.beginSweep(strip, isSolo(), e.getScreenPosition().toFloat());
        }
        void mouseDrag(const juce::MouseEvent& e) override { strip.mixer.sweepTo(e.getScreenPosition().toFloat()); }
        void mouseUp(const juce::MouseEvent&) override { strip.mixer.endSweep(); }
        Strip& strip;
    };
    void report(const juce::Result& result) { if (result.failed() && mixer.onResult) mixer.onResult(result); }
    // A host menu acts on the selected channel, so the strip makes itself the selection first.
    void ask(const std::function<void()>& action)
    {
        if (session.selectedTrackIdentity() != track) mixer.select(track, false);
        if (action) action();
        mixer.changed();
    }
    void ask(const std::function<void(int)>& action, int slot)
    {
        if (session.selectedTrackIdentity() != track) mixer.select(track, false);
        if (action) action(slot);
        mixer.changed();
    }
    // The gang: every selected channel when this strip is part of a multi-selection.
    std::vector<juce::ValueTree> targets(std::optional<Parameter> parameter) const
    {
        const auto& selection = session.selectedTrackIdentities();
        if (selection.size() < 2 || std::find(selection.begin(), selection.end(), track) == selection.end()) return { track };
        std::vector<juce::ValueTree> result;
        for (const auto& candidate : selection)
        {
            const bool master = session.role(candidate) == ProjectSession::TrackRole::master;
            // The master has no input trim, no width stage and no solo.
            if (master && parameter && (*parameter == Parameter::trim || *parameter == Parameter::width)) continue;
            result.push_back(candidate);
        }
        return result;
    }
    template <typename Knob>
    void bind(Knob& knob, Parameter parameter, const juce::String& undoName, double reset)
    {
        knob.setDoubleClickReturnValue(true, reset, juce::ModifierKeys::altModifier);
        knob.setScrollWheelEnabled(false);
        knob.onDragStart = [this, &knob, parameter, undoName]
        {
            if (knob.resetting) return;
            dragging = true;
            origins.clear();
            for (const auto& target : targets(parameter)) origins.emplace_back(target, session.channelValue(parameter, target));
            origin = session.channelValue(parameter, track);
            session.beginChannelGesture(undoName);
        };
        knob.onDragEnd = [this]
        {
            if (!dragging) return;
            dragging = false;
            session.endChannelGesture();
            mixer.changed();
        };
        knob.onValueChange = [this, &knob, parameter]
        {
            updateReadouts();
            if (knob.resetting)
            {
                std::vector<std::pair<juce::ValueTree, double>> absolute;
                for (const auto& target : targets(parameter)) absolute.emplace_back(target, knob.getValue());
                report(session.offsetChannels(parameter, absolute, 0.0));
                if (!dragging) mixer.changed();
                return;
            }
            if (dragging)
            {
                report(session.offsetChannels(parameter, origins, knob.getValue() - origin));
                if (mixer.onLiveChanged) mixer.onLiveChanged();
            }
        };
    }
    void updateReadouts()
    {
        faderValue.setText(dbText(fader.getValue()), juce::dontSendNotification);
        panValue.setText(panText(pan.getValue()), juce::dontSendNotification);
        trimValue.setText(dbText(trim.getValue()), juce::dontSendNotification);
        widthValue.setText(widthText(width.getValue()), juce::dontSendNotification);
    }
    juce::TextButton& button(const juce::String& text, const juce::String& tip, std::function<void()> action)
    {
        auto created = std::make_unique<juce::TextButton>(text);
        auto& b = *created;
        b.setTitle(text);
        b.setTooltip(tip);
        b.onClick = std::move(action);
        b.setWantsKeyboardFocus(false);
        b.setMouseClickGrabsKeyboardFocus(false);
        sections.addAndMakeVisible(b);
        owned.push_back(std::move(created));
        return b;
    }
    style::SlotButton& slot(const juce::String& text, bool active, bool muted)
    {
        auto created = std::make_unique<style::SlotButton>(text);
        auto& b = *created;
        b.setTitle(text);
        b.setTooltip(text + ". Click to open, right-click for its menu.");
        const auto fill = active ? palette::content : palette::field;
        b.setColour(juce::TextButton::buttonColourId, fill);
        b.setColour(juce::TextButton::textColourOffId, muted ? palette::disabled : active ? foregroundOn(fill) : palette::text);
        b.setWantsKeyboardFocus(false);
        b.setMouseClickGrabsKeyboardFocus(false);
        sections.addAndMakeVisible(b);
        owned.push_back(std::move(created));
        return b;
    }
    style::PowerButton& power(const juce::String& title, bool on)
    {
        auto created = std::make_unique<style::PowerButton>(title);
        auto& b = *created;
        b.setToggleState(on, juce::dontSendNotification);
        sections.addAndMakeVisible(b);
        owned.push_back(std::move(created));
        return b;
    }

    ProjectSession::TrackRole role = ProjectSession::TrackRole::hybrid;
    // Clips the scrolling sections between the name and the fixed bottom.
    juce::Component sections;
    EqCurveView eqCurve { session };
    style::ChannelNameLabel name;
    // Tab commits the rename and edits the next strip's name (Shift-Tab the previous), as in the arrangement.
    struct TabKeys final : juce::KeyListener
    {
        explicit TabKeys(Strip& s) : strip(s) {}
        bool keyPressed(const juce::KeyPress& key, juce::Component*) override
        {
            if (key.getKeyCode() != juce::KeyPress::tabKey) return false;
            strip.renameNext(key.getModifiers().isShiftDown() ? -1 : 1);
            return true;
        }
        Strip& strip;
    };
    TabKeys tabKeys { *this };
    ResetSlider fader, pan, trim;
    ResetWidth width;
    void automationMenuFor(const juce::String& key, juce::Component& anchor)
    {
        if (!track.isValid() || key.isEmpty()) return;
        automationMenu::show(session, track, key, anchor, [this] { mixer.changed(); },
                             [this](const juce::Result& r) { report(r); }, mixer.commandShortcut);
    }
    juce::Label faderValue, panValue, trimValue, widthValue;
    SweepButton mute { *this, false }, solo { *this, true };
    style::FreezeButton freeze; // D81
    style::DisableButton disable; // D83
    style::TrackStateButton arm { style::TrackStateButton::Kind::record }, monitor { style::TrackStateButton::Kind::monitor };
    juce::TextButton output, macros;
    AutomationModeChip modeChip;
    std::vector<std::unique_ptr<juce::Component>> owned;
    std::vector<juce::Component*> inputRows;
    std::vector<std::pair<juce::Component*, juce::Component*>> insertRows, sendRows;
    struct LiveSend { int aux = 0; juce::Slider* level = nullptr; juce::Label* readout = nullptr; };
    std::vector<LiveSend> liveSends;
    // Aligned with sendRows: the pre/post glyph and the power; null for the "+" row.
    std::vector<std::pair<juce::Component*, juce::Component*>> sendSides;
    std::vector<juce::Label*> sendValues; // aligned with sendRows; null for the "+" row
    std::vector<std::pair<juce::ValueTree, double>> origins;
    double origin = 0;
    bool dragging = false, dragStarted = false;
    juce::String builtSignature;
    Metrics metrics;
    juce::Rectangle<int> iconArea; // D149, empty while the mixer shows no icons
    juce::Rectangle<int> meterArea, reductionArea;
    float reduction = 0.0f; // D140
    ProjectSession::MeterBallistics ballistics;
    int clipTicks = 0;
};

//==============================================================================
Mixer::Mixer(ProjectSession& s) : session(s)
{
    setTitle("Mixer");
    // D101 fix: a click on the mixer focuses the mixer itself. Without it JUCE hands the focus to the
    // first focusable child, the search field.
    setWantsKeyboardFocus(true);
    bankView.setViewedComponent(&bankContent, false);
    bankView.setScrollBarsShown(false, true);
    addAndMakeVisible(bankView);
    bankContent.onPaint = [this](juce::Graphics& g) { paintBars(g); };
    bankContent.onTooltip = [this] { return barTooltip(bankContent.getMouseXYRelative()); };
    // Nested, so the empty viewport area beyond the last strip reports double-clicks too (D93).
    bankView.addMouseListener(this, true);
    bankView.getHorizontalScrollBar().addListener(this);
    sectionScroll.addListener(this);
    sectionScroll.setAutoHide(true);
    addAndMakeVisible(sectionScroll);
    search.setTitle("Find channel by name");
    search.onTextChange = [this] { filterChanged(); };
    search.onEscape = [this] { grabKeyboardFocus(); };
    setSearchHint({});
    addAndMakeVisible(search);
    startTimerHz(25);
}

void Mixer::focusSearch() { search.grabKeyboardFocus(); }

void Mixer::setSearchHint(const juce::String& shortcut)
{
    search.setTextToShowWhenEmpty("Find channel", palette::secondary);
    search.setShortcutHint(shortcut);
}

void Mixer::filterChanged()
{
    const auto next = trackFilter::normalised(search.getText());
    if (next == filter) return;
    filter = next;
    rebuild();
}

Mixer::~Mixer() { stopTimer(); }

void Mixer::paint(juce::Graphics& g)
{
    g.fillAll(palette::background);
    if (filter.isNotEmpty())
    {
        // D101: the count beside the field, and the reason when nothing matches.
        const int total = unfilteredCount;
        int shown = 0;
        for (const auto& column : layout.bank) if (column.track.isValid()) ++shown;
        g.setColour(palette::secondary);
        g.setFont(style::font(style::metrics::small));
        g.drawText(juce::String(shown) + " of " + juce::String(total) + " channels" + juce::String::fromUTF8(" \xc2\xb7 ") + "Esc clears",
                   search.getRight() + 10, search.getY(), 220, search.getHeight(), juce::Justification::centredLeft, true);
        if (shown == 0)
            g.drawText("No channels match \"" + search.getText().trim() + "\"", bankView.getBounds().reduced(16, 0).withTrimmedTop(16).withHeight(20),
                       juce::Justification::centredLeft, true);
    }
    paintCables(g);
}

// FL-style patch cables hang under the strips: red from a send to its FX return, blue from a
// track output to a bus. Cables touching the selection are lit, the rest stay dim.
std::vector<Mixer::Cable> Mixer::cables() const
{
    const auto& selection = session.selectedTrackIdentities();
    const auto selected = [&](const juce::ValueTree& t) { return std::find(selection.begin(), selection.end(), t) != selection.end(); };
    const auto centre = [&](const juce::ValueTree& t) -> std::optional<float>
    {
        for (const auto& strip : dock) if (strip->track == t) return static_cast<float>(strip->getBounds().getCentreX());
        for (const auto& strip : bank)
            if (strip->track == t)
            {
                const int x = strip->getBounds().getCentreX() - bankView.getViewPositionX();
                if (x >= 0 && x <= bankView.getWidth()) return static_cast<float>(x);
            }
        return std::nullopt;
    };
    std::vector<Cable> cables;
    const auto buses = session.fxBuses();
    for (const auto* list : { &bank, &dock })
        for (const auto& strip : *list)
        {
            const auto& source = strip->track;
            const auto from = source.isValid() ? centre(source) : std::nullopt;
            if (!from) continue;
            for (const auto& send : session.sends(source))
                for (const auto& bus : buses)
                    if (bus.bus == send.bus)
                        if (const auto to = centre(bus.track))
                            cables.push_back({ *from, *to, roleColour(session.role(bus.track)), selected(source) || selected(bus.track) });
            const auto destination = session.trackOutputDestination(source);
            if (!destination.isValid() || session.role(destination) != ProjectSession::TrackRole::bus) continue;
            // A bus folder's members feed the bus that leads them under the folder bar: no cable.
            bool ownFolder = false;
            for (const auto& id : strip->folders) ownFolder = ownFolder || session.folder(id).bus == destination;
            if (!ownFolder)
                if (const auto to = centre(destination))
                    cables.push_back({ *from, *to, roleColour(ProjectSession::TrackRole::bus), selected(source) || selected(destination) });
        }
    std::stable_sort(cables.begin(), cables.end(), [](const auto& a, const auto& b) { return !a.active && b.active; });
    return cables;
}

void Mixer::paintCables(juce::Graphics& g)
{
    const float top = static_cast<float>(getHeight() - cableHeight) + 6.0f;
    for (const auto& cable : cables())
    {
        const auto colour = cable.colour.brighter(0.25f).withAlpha(cable.active ? 1.0f : 0.3f);
        const float sag = juce::jmin(static_cast<float>(cableHeight) - 10.0f, 10.0f + std::abs(cable.to - cable.from) * 0.12f);
        juce::Path wire;
        wire.startNewSubPath(cable.from, top);
        wire.cubicTo(cable.from, top + sag * 1.3f, cable.to, top + sag * 1.3f, cable.to, top);
        g.setColour(colour);
        g.strokePath(wire, juce::PathStrokeType(cable.active ? 2.0f : 1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.fillEllipse(cable.from - 3.0f, top - 3.0f, 6.0f, 6.0f);
        g.drawEllipse(cable.to - 4.0f, top - 4.0f, 8.0f, 8.0f, 1.5f);
    }
}

void Mixer::beginSweep(Strip& from, bool solo, juce::Point<float> screen)
{
    const auto& track = from.track;
    sweepSolo = solo;
    sweepValue = !(solo ? session.trackSoloed(track) : session.trackMuted(track));
    sweeping = true;
    sweepPoint = screen;
    session.beginTrackStateGesture(solo);
    applySweep(from.targets(std::nullopt));
}

void Mixer::sweepTo(juce::Point<float> screen)
{
    if (!sweeping) return;
    const juce::Line<float> path(sweepPoint, screen);
    sweepPoint = screen;
    const auto bankArea = bankView.getScreenBounds();
    std::vector<juce::ValueTree> hit;
    for (const auto* list : { &bank, &dock })
        for (const auto& strip : *list)
        {
            if (!strip->track.isValid()) continue;
            const auto& button = sweepSolo ? strip->solo : strip->mute;
            const auto area = button.getScreenBounds();
            // Bank strips scrolled out of the viewport (or under the dock) are not swept.
            if (!button.isVisible() || (list == &bank && !bankArea.contains(area.getCentre()))) continue;
            if (area.toFloat().intersects(path)) hit.push_back(strip->track);
        }
    applySweep(hit);
}

void Mixer::applySweep(const std::vector<juce::ValueTree>& targets)
{
    if (targets.empty()) return;
    const auto result = session.setTrackState(targets, sweepSolo, sweepValue);
    if (result.failed() && onResult) onResult(result);
    for (auto* list : { &bank, &dock })
        for (auto& strip : *list) strip->sync();
}

void Mixer::endSweep()
{
    if (!sweeping) return;
    sweeping = false;
    session.endTrackStateGesture();
    changed();
}

void Mixer::changed()
{
    if (onChanged) onChanged();
    refresh();
}

void Mixer::renameNext(const juce::ValueTree& from, int delta)
{
    std::vector<Strip*> named;
    for (auto* list : { &bank, &dock })
        for (auto& strip : *list)
            if (strip->hasTrack() && (strip->identity() == from || session.role(strip->identity()) != ProjectSession::TrackRole::master))
                named.push_back(strip.get());
    const auto count = static_cast<int>(named.size());
    for (int i = 0; i < count; ++i)
        if (named[static_cast<size_t>(i)]->identity() == from)
        {
            auto* next = named[static_cast<size_t>(((i + delta) % count + count) % count)];
            // Bring a bank strip scrolled out of view back in before editing it.
            if (bankContent.isParentOf(next))
            {
                const auto view = bankView.getViewArea();
                if (next->getX() < view.getX()) bankView.setViewPosition(next->getX(), view.getY());
                else if (next->getRight() > view.getRight()) bankView.setViewPosition(next->getRight() - view.getWidth(), view.getY());
            }
            next->rename();
            return;
        }
}

juce::String Mixer::structureSignature() const
{
    juce::String signature = juce::String(session.mixerSections()) + "|" + juce::String(session.fxBuses().size()) + "|q" + filter;
    const auto current = session.mixerLayout(filter);
    for (const auto& column : current.bank)
        signature += "|" + column.folders.joinIntoString("/") + ":" + (column.track.isValid()
            ? column.track[tracktion::IDs::id].toString() : juce::String("-"))
            + (column.instrument.isValid() ? "@" + column.instrument[tracktion::IDs::id].toString() : juce::String());
    for (const auto& channel : current.dock) signature += "|d" + channel[tracktion::IDs::id].toString();
    for (const auto& folder : session.folders()) signature += "|f" + folder.id + folder.name + folder.colour.toString();
    return signature;
}

//==============================================================================
class Mixer::MacroColumn final : public juce::Component
{
public:
    static constexpr int gridTop = 24;
    MacroColumn(Mixer& m, const juce::ValueTree& t) : mixer(m), track(t), grid(m.session)
    {
        setTitle(m.session.trackName(track) + " macros");
        toggle.onClick = [this] { mixer.toggleMacroColumn(track); };
        addAndMakeVisible(toggle);
        grid.onChanged = [this] { mixer.changed(); };
        grid.onResult = [this](const juce::Result& r) { if (mixer.onResult) mixer.onResult(r); };
        grid.commandShortcut = [this](int id) { return mixer.commandShortcut ? mixer.commandShortcut(id) : juce::String(); };
        addChildComponent(grid);
        sync();
    }
    void sync()
    {
        grid.show(track);
        const bool open = mixer.macroColumnOpen(track);
        toggle.setButtonText(juce::String::fromUTF8("◂"));
        toggle.setTitle(mixer.session.trackName(track) + ": close the macro column");
        toggle.setTooltip(toggle.getTitle());
        setVisible(open);
        grid.setVisible(open);
        resized();
        repaint();
    }
    void paint(juce::Graphics& g) override
    {
        g.setColour(palette::surface);
        g.fillRect(getLocalBounds().reduced(1, 0));
        g.setColour(mixer.session.trackColour(track));
        g.fillRect(1, 0, getWidth() - 2, 3);
        g.setColour(palette::secondary);
        g.setFont(style::font(style::metrics::small).boldened());
        g.drawText("MACROS", 4, 6, getWidth() - 24, 14, juce::Justification::centredLeft, false);
    }
    void resized() override
    {
        toggle.setBounds(getWidth() - 18, 5, 16, 16);
        grid.setBounds(2, gridTop, std::max(0, getWidth() - 4), std::max(0, getHeight() - gridTop - 2));
    }
    Mixer& mixer;
    juce::ValueTree track;
    PinnedMacroGrid grid;
    juce::TextButton toggle;
};

bool Mixer::macroColumnOpen(const juce::ValueTree& track) const
{
    const auto found = columnOpen.find(track[tracktion::IDs::id].toString());
    return found != columnOpen.end() ? found->second : track == session.selectedTrackIdentity();
}

void Mixer::toggleMacroColumn(const juce::ValueTree& track)
{
    columnOpen[track[tracktion::IDs::id].toString()] = !macroColumnOpen(track);
    syncMacroColumns();
    for (auto* list : { &bank, &dock })
        for (auto& strip : *list) if (strip->track == track) strip->build();
    layoutStrips();
    repaint();
}

juce::Component* Mixer::macroColumnFor(const juce::ValueTree& track) const
{
    const auto found = macroColumns.find(track[tracktion::IDs::id].toString());
    return found != macroColumns.end() ? found->second.get() : nullptr;
}

// A short mixer wraps the macros into more columns rather than hiding any.
int Mixer::columnWidth(const juce::ValueTree& track, int height) const
{
    const auto found = track.isValid() ? macroColumns.find(track[tracktion::IDs::id].toString()) : macroColumns.end();
    if (found == macroColumns.end() || !macroColumnOpen(track)) return 0;
    const int perColumn = std::max(1, (height - MacroColumn::gridTop - 2) / PinnedMacroGrid::cellHeight);
    const int columns = std::max(1, (found->second->grid.count() + perColumn - 1) / perColumn);
    return columns * columnOpenWidth;
}

// A column exists beside every strip whose track has pinned macros.
void Mixer::syncMacroColumns()
{
    std::set<juce::String> wanted;
    for (auto* list : { &bank, &dock })
        for (auto& strip : *list)
        {
            if (!strip->track.isValid() || !session.hasPinnedMacros(strip->track)) continue;
            const auto id = strip->track[tracktion::IDs::id].toString();
            wanted.insert(id);
            auto& column = macroColumns[id];
            if (column == nullptr)
            {
                column = std::make_unique<MacroColumn>(*this, strip->track);
                (list == &bank ? static_cast<juce::Component&>(bankContent) : static_cast<juce::Component&>(*this)).addAndMakeVisible(*column);
            }
            else column->sync();
        }
    for (auto it = macroColumns.begin(); it != macroColumns.end();)
        it = wanted.count(it->first) ? std::next(it) : macroColumns.erase(it);
}

void Mixer::syncValues()
{
    if (!isShowing()) return;
    for (auto* list : { &bank, &dock })
        for (auto& strip : *list) strip->syncValues();
}

void Mixer::refresh()
{
    const auto signature = structureSignature();
    if (signature != renderedStructure) { rebuild(); return; }
    for (auto* list : { &bank, &dock })
        for (auto& strip : *list) strip->build();
    syncMacroColumns();
    layoutStrips();
    repaint(0, getHeight() - cableHeight, getWidth(), cableHeight);
}

void Mixer::rebuild()
{
    for (auto* list : { &bank, &dock })
        for (auto& strip : *list) if (strip->isMouseButtonDown(true)) return;
    renderedStructure = structureSignature();
    layout = session.mixerLayout(filter);
    unfilteredCount = 0;
    if (filter.isNotEmpty())
        for (const auto& column : session.mixerLayout().bank) if (column.track.isValid()) ++unfilteredCount;
    macroColumns.clear();
    bank.clear();
    dock.clear();
    for (const auto& column : layout.bank)
    {
        bank.push_back(std::make_unique<Strip>(*this, column.track, column.folders));
        bankContent.addAndMakeVisible(*bank.back());
    }
    for (const auto& channel : layout.dock)
    {
        dock.push_back(std::make_unique<Strip>(*this, channel, juce::StringArray()));
        addAndMakeVisible(*dock.back());
    }
    // Contiguous columns sharing a folder at a depth form one bar.
    bars.clear();
    barDepth = 0;
    for (const auto& column : layout.bank) barDepth = juce::jmax(barDepth, column.folders.size());
    for (int depth = 0; depth < barDepth; ++depth)
        for (int i = 0; i < static_cast<int>(layout.bank.size()); ++i)
        {
            const auto& chain = layout.bank[static_cast<size_t>(i)].folders;
            if (depth >= chain.size()) continue;
            if (!bars.empty() && bars.back().depth == depth && bars.back().folder == chain[depth] && bars.back().last == i - 1)
                bars.back().last = i;
            else bars.push_back({ chain[depth], depth, i, i });
        }
    // D150: an instrument with output channels and the channels shown beside it, one row under their folders' bars.
    for (int i = 0; i < static_cast<int>(layout.bank.size()); ++i)
        if (const auto& column = layout.bank[static_cast<size_t>(i)]; column.instrument.isValid())
        {
            barDepth = juce::jmax(barDepth, column.folders.size() + 1);
            if (!bars.empty() && bars.back().instrument == column.instrument && bars.back().last == i - 1) bars.back().last = i;
            else bars.push_back({ {}, column.folders.size(), i, i, column.instrument });
        }
    syncMacroColumns();
    layoutStrips();
    repaint();
}

void Mixer::resized() { layoutStrips(); }

int Mixer::minimumHeight() const
{
    Strip::Metrics metrics;
    metrics.sections = session.mixerSections();
    return searchHeight + cableHeight + barDepth * barHeight + bankView.getScrollBarThickness() + topGap + Strip::bottomMinimum(metrics);
}

void Mixer::layoutStrips()
{
    const int stripWidth = style::metrics::channelWidth;
    const int scrollBar = 10;
    Strip::Metrics metrics;
    metrics.sections = session.mixerSections();
    metrics.icons = trackIcons::shown(session.applicationSettings(), trackIcons::mixer);
    for (auto* list : { &bank, &dock })
        for (auto& strip : *list)
            if (strip->track.isValid())
            {
                metrics.inserts = juce::jmax(metrics.inserts, strip->insertCount());
                metrics.sends = juce::jmax(metrics.sends, strip->sendCount());
            }
    const int barsHeight = barDepth * barHeight;
    // Aligned with the first strip and the Sections button above it.
    search.setBounds(0, (searchHeight - 22) / 2, 200, 22);
    const int viewHeight = juce::jmax(0, getHeight() - cableHeight - searchHeight);
    const int wanted = Strip::sectionsHeight(metrics);
    // Once the sections have scrolled away the fixed bottom stops shrinking; a shorter mixer clips it.
    const int stripHeight = juce::jmax(topGap + Strip::bottomMinimum(metrics),
                                       viewHeight - barsHeight - bankView.getScrollBarThickness());
    metrics.sectionHeight = juce::jlimit(0, wanted, stripHeight - topGap - Strip::bottomMinimum(metrics));
    sectionScroll.setRangeLimits(0, wanted);
    sectionScroll.setCurrentRange(sectionScroll.getCurrentRangeStart(), metrics.sectionHeight, juce::dontSendNotification);
    metrics.scroll = juce::roundToInt(sectionScroll.getCurrentRangeStart());
    // The bank never stretches: strips keep their width and empty space stays empty. A strip's
    // macro column sits right of it and pushes the next strip along.
    int dockWidth = 0;
    for (auto& strip : dock) dockWidth += stripWidth + columnWidth(strip->track, stripHeight);
    const int dockX = getWidth() - dockWidth;
    sectionScroll.setBounds(dockX - scrollBar - 4, searchHeight + barsHeight + topGap, scrollBar, metrics.sectionHeight);
    sectionScroll.setVisible(wanted > metrics.sectionHeight);
    const int bankWidth = juce::jmax(0, dockX - (sectionScroll.isVisible() ? scrollBar + 8 : 4));
    bankView.setBounds(0, searchHeight, bankWidth, viewHeight);
    bankX.clear();
    int x = 0;
    // Bank strips sit in the viewport; the dock sits on the mixer itself, under the search row.
    const auto place = [&](Strip& strip, int left, int top)
    {
        strip.setBounds(left, top, stripWidth, stripHeight);
        strip.setMetrics(metrics);
        const int column = columnWidth(strip.track, stripHeight);
        if (auto* macros = macroColumnFor(strip.track)) macros->setBounds(left + stripWidth, top, column, stripHeight);
        return left + stripWidth + column;
    };
    for (auto& strip : bank) { bankX.push_back(x); x = place(*strip, x, barsHeight); }
    bankContent.setSize(x, barsHeight + stripHeight);
    x = dockX;
    for (auto& strip : dock) x = place(*strip, x, searchHeight + barsHeight);
}

void Mixer::paintBars(juce::Graphics& g)
{
    g.setFont(style::font(style::metrics::small));
    for (const auto& bar : bars)
    {
        if (bar.instrument.isValid()) { paintOutputsBar(g, bar); continue; }
        const auto definition = session.folder(bar.folder);
        const auto area = barBounds(bar);
        const auto colour = definition.colour.getAlpha() > 0 ? definition.colour : palette::secondary;
        g.setColour(palette::surface);
        g.fillRect(area);
        g.setColour(colour.withAlpha(style::trackWashAlpha));
        g.fillRect(area);
        const bool collapsed = session.mixerFolderCollapsed(bar.folder);
        style::drawDisclosure(g, juce::Rectangle<float>(16.0f, 16.0f).withCentre(area.withWidth(barHeight).toFloat().getCentre()), !collapsed, palette::text);
        g.setColour(palette::text);
        g.drawText(shownBarName(bar), area.withTrimmedLeft(barHeight + 2), juce::Justification::centredLeft, true);
    }
    if (dropMarker >= 0)
    {
        g.setColour(palette::accent);
        g.fillRect((dropMarker < static_cast<int>(bankX.size()) ? bankX[(size_t) dropMarker] : bankContent.getWidth()) - 1, barDepth * barHeight, 2, bankContent.getHeight() - barDepth * barHeight);
    }
}

// D150: open, the instrument's name and how many outputs it has; closed, over one strip, the count alone.
void Mixer::paintOutputsBar(juce::Graphics& g, const Bar& bar)
{
    auto area = barBounds(bar);
    const bool open = outputsBarOpen(bar);
    g.setColour(palette::surface);
    g.fillRect(area);
    g.setColour(palette::secondary.withAlpha(style::trackWashAlpha));
    g.fillRect(area);
    style::drawDisclosure(g, juce::Rectangle<float>(16.0f, 16.0f).withCentre(area.withWidth(barHeight).toFloat().getCentre()), open, palette::text);
    area = area.withTrimmedLeft(barHeight + 2).withTrimmedRight(6);
    const auto count = outputCountText(static_cast<int>(session.outputChannels(bar.instrument).size()));
    const auto plain = style::font(style::metrics::small);
    g.setColour(palette::text);
    if (open)
    {
        const int width = juce::GlyphArrangement::getStringWidthInt(plain, count) + 2;
        // A group of one shown channel (a search) has room for its name only.
        if (area.getWidth() >= width + 60)
        {
            g.setFont(plain);
            g.drawText(count, area.removeFromRight(width), juce::Justification::centredRight, false);
            area.removeFromRight(6);
        }
    }
    g.setFont(plain.boldened());
    g.drawText(open ? style::shortenName(plain.boldened(), session.trackName(bar.instrument), static_cast<float>(area.getWidth())) : count,
               area, juce::Justification::centredLeft, true);
    g.setFont(plain);
}
bool Mixer::outputsBarOpen(const Bar& bar) const { return filter.isNotEmpty() || !session.outputsCollapsed(bar.instrument, true); }

juce::Rectangle<int> Mixer::barBounds(const Bar& bar) const
{
    const auto left = [this](int i) { return juce::isPositiveAndBelow(i, static_cast<int>(bankX.size())) ? bankX[(size_t) i] : i * style::metrics::channelWidth; };
    const int right = juce::isPositiveAndBelow(bar.last + 1, static_cast<int>(bankX.size())) ? left(bar.last + 1) : bankContent.getWidth();
    return { left(bar.first), bar.depth * barHeight, std::max(0, right - left(bar.first)), barHeight - 2 };
}

juce::String Mixer::shownBarName(const Bar& bar) const
{
    const auto definition = session.folder(bar.folder);
    const auto font = style::font(style::metrics::small);
    const juce::String suffix = definition.hasBus() ? "  BUS" : "";
    const auto room = static_cast<float>(barBounds(bar).getWidth() - barHeight - 2) - juce::GlyphArrangement::getStringWidth(font, suffix);
    return style::shortenName(font, definition.name, room) + suffix;
}

juce::String Mixer::barTooltip(juce::Point<int> position) const
{
    for (const auto& bar : bars)
        if (!barBounds(bar).contains(position)) continue;
        else if (bar.instrument.isValid())
            return (outputsBarOpen(bar) ? "Hide the output channels of " : "Show the output channels of ") + session.trackName(bar.instrument);
        else if (const auto name = session.folder(bar.folder).name; !shownBarName(bar).startsWith(name)) return name;
    return {};
}

juce::Rectangle<int> Mixer::folderBarBounds(const juce::String& folder) const
{
    for (const auto& bar : bars)
        if (folder.isNotEmpty() && bar.folder == folder) return barBounds(bar);
    return {};
}

juce::Rectangle<int> Mixer::outputsBarBounds(const juce::ValueTree& instrument) const
{
    for (const auto& bar : bars)
        if (bar.instrument.isValid() && bar.instrument == instrument) return barBounds(bar);
    return {};
}

void Mixer::mouseDown(const juce::MouseEvent& e)
{
    if (e.eventComponent == &bankContent)
    {
        const auto position = e.getEventRelativeTo(&bankContent).getPosition();
        for (const auto& bar : bars)
            if (barBounds(bar).contains(position))
            {
                // The mixer's own disclosure: the arrangement keeps its folders as they are.
                if (bar.instrument.isValid())
                {
                    session.setOutputsCollapsed(bar.instrument, true, !session.outputsCollapsed(bar.instrument, true));
                    changed();
                    return;
                }
                session.setMixerFolderCollapsed(bar.folder, !session.mixerFolderCollapsed(bar.folder));
                changed();
                return;
            }
    }
    if (!emptyBankSpace(e)) return;
    // D100: empty bank space offers the creation menu at the pointer; Cmd+click creates an audio track.
    if (e.mods.isPopupMenu()) { if (onEmptySpaceMenu) onEmptySpaceMenu(e.getScreenPosition()); return; }
    if (e.mods.isLeftButtonDown() && e.mods.isCommandDown())
    {
        if (onResult) onResult(session.addAudioTrack());
        else session.addAudioTrack();
        changed();
    }
}

// Empty space in the musical bank, after or between the strips; the FX/bus dock is never empty space (D93).
bool Mixer::emptyBankSpace(const juce::MouseEvent& e) const
{
    auto* clicked = e.eventComponent;
    if (dynamic_cast<juce::ScrollBar*>(clicked) != nullptr) return false;
    if (clicked == this) return e.x < bankView.getRight();
    if (clicked == &bankContent)
    {
        const auto position = e.getPosition();
        return std::none_of(bars.begin(), bars.end(), [&](const auto& bar) { return barBounds(bar).contains(position); });
    }
    return bankView.isParentOf(clicked) && !bankContent.isParentOf(clicked);
}

void Mixer::mouseDoubleClick(const juce::MouseEvent& e)
{
    // D93/D100: empty space in the musical bank creates one MIDI track; the dock creates nothing.
    if (!e.mods.isLeftButtonDown() || e.mods.isPopupMenu() || e.mods.isCommandDown() || !emptyBankSpace(e)) return;
    if (onResult) onResult(session.addTrack());
    else session.addTrack();
    changed();
}

void Mixer::select(const juce::ValueTree& track, bool extend)
{
    std::vector<juce::ValueTree> shown;
    for (auto* list : { &bank, &dock })
        for (auto& strip : *list) if (strip->identity().isValid()) shown.push_back(strip->identity());
    if (!extend || !session.selectTrackRange(shown, track)) session.selectTrack(trackIndex(session, track));
    if (onChanged) onChanged();
    for (auto* list : { &bank, &dock })
        for (auto& strip : *list) strip->repaint();
    repaint(0, getHeight() - cableHeight, getWidth(), cableHeight);
}

int Mixer::dropColumn(juce::Point<int> screen) const
{
    const auto local = bankContent.getLocalPoint(nullptr, screen);
    // The nearest gap between strips, columns included.
    int best = 0;
    for (int i = 0; i <= static_cast<int>(bank.size()); ++i)
    {
        const int edge = i < static_cast<int>(bankX.size()) ? bankX[(size_t) i] : bankContent.getWidth();
        const int bestEdge = best < static_cast<int>(bankX.size()) ? bankX[(size_t) best] : bankContent.getWidth();
        if (std::abs(local.x - edge) < std::abs(local.x - bestEdge)) best = i;
    }
    return best;
}

void Mixer::dragStrip(juce::Point<int> screen)
{
    dropMarker = dropColumn(screen);
    bankContent.repaint();
}

std::pair<int, juce::String> Mixer::dropPlace(juce::Point<int> screen, juce::ValueTree* before) const
{
    const int column = dropColumn(screen);
    // Before the column under the drop, in that column's folder; past the end, after the last.
    juce::ValueTree next;
    juce::String folder;
    if (column < static_cast<int>(layout.bank.size()))
    {
        next = layout.bank[static_cast<size_t>(column)].track;
        const auto& chain = layout.bank[static_cast<size_t>(column)].folders;
        folder = chain.isEmpty() ? juce::String() : chain[chain.size() - 1];
    }
    else if (!layout.bank.empty())
    {
        const auto& last = layout.bank.back();
        folder = last.folders.isEmpty() ? juce::String() : last.folders[last.folders.size() - 1];
    }
    int index = next.isValid() ? trackIndex(session, next) : -1;
    if (index < 0)
    {
        // After the last bank channel: one past its index.
        for (auto it = layout.bank.rbegin(); it != layout.bank.rend() && index < 0; ++it)
            if (it->track.isValid()) index = trackIndex(session, it->track) + 1;
        index = juce::jmax(0, index);
    }
    if (before) *before = next;
    return { index, folder };
}

void Mixer::dropStrip(const juce::ValueTree& track, juce::Point<int> screen)
{
    dropMarker = -1;
    bankContent.repaint();
    juce::ValueTree before;
    const auto [index, folder] = dropPlace(screen, &before);
    if (before == track) return;
    const auto result = session.placeTrack(track, index, folder);
    if (result.failed() && onResult) onResult(result);
    changed();
}

// D94: a track preset or a plugin from the Browser. A plugin on a strip lands in its Plugin slot or between
// its inserts (an effect gets a rack of its own); anything else lands between strips like a moved strip,
// and an effect off the strips lands nowhere.
Mixer::Strip* Mixer::stripAt(juce::Point<int> screen) const
{
    for (auto* list : { &bank, &dock })
        for (auto& strip : *list)
            if (strip->hasTrack() && strip->isVisible() && strip->getScreenBounds().contains(screen)) return strip.get();
    return nullptr;
}

void Mixer::startInsertDrag(const juce::ValueTree& track, int slot, juce::Component& source)
{
    auto* container = juce::DragAndDropContainer::findParentDragContainerFor(&source);
    if (container == nullptr || session.isRecording()) return;
    insertDrag = { track, slot };
    container->startDragging(insertDragDescription, &source, juce::ScaledImage(source.createComponentSnapshot(source.getLocalBounds())), false);
}

bool Mixer::isInsertDrag(const SourceDetails& details) const
{
    return details.description.toString() == insertDragDescription && insertDrag.track.isValid();
}

bool Mixer::isInterestedInDragSource(const SourceDetails& details)
{
    return isInsertDrag(details) || PresetList::isTrackPresetDrag(details.description) || PresetList::isPresetDrag(details.description)
        || PluginList::pluginFor(details.description).has_value();
}

void Mixer::itemDragMove(const SourceDetails& details)
{
    const auto screen = localPointToGlobal(details.localPosition);
    if (isInsertDrag(details))
    {
        // An insert lands between the inserts of any strip that takes effects; the Plugin row means first.
        auto* over = stripAt(screen);
        for (auto* list : { &bank, &dock })
            for (auto& other : *list)
                other->setDropSlot(other.get() != over ? Strip::noDrop : std::max(-1, over->dropSlotAt(screen) == Strip::instrumentSlot ? 0 : over->dropSlotAt(screen)));
        return;
    }
    const auto plugin = PluginList::pluginFor(details.description);
    const bool rack = PresetList::isPresetDrag(details.description);
    auto* strip = plugin || rack ? stripAt(screen) : nullptr;
    // An instrument takes the Plugin slot; a plugin lands between the inserts; a rack goes to the end of the chain.
    const bool instrument = plugin ? plugin->isInstrument : PresetList::dragIsInstrument(details.description);
    for (auto* list : { &bank, &dock })
        for (auto& other : *list)
            // D100: an instrument shows no target over a strip without a Plugin slot.
            other->setDropSlot(other.get() != strip ? Strip::noDrop
                               : instrument ? (trackKind::isMidi(strip->identity()) ? Strip::instrumentSlot : Strip::noDrop)
                               : plugin ? strip->dropSlotAt(screen) : -1);
    const int marker = strip == nullptr && (!plugin || plugin->isInstrument) && bankView.getScreenBounds().contains(screen) ? dropColumn(screen) : -1;
    if (marker != dropMarker) { dropMarker = marker; bankContent.repaint(); }
}

void Mixer::itemDragExit(const SourceDetails&)
{
    for (auto* list : { &bank, &dock })
        for (auto& strip : *list) strip->setDropSlot(Strip::noDrop);
    dropMarker = -1;
    bankContent.repaint();
}

void Mixer::itemDropped(const SourceDetails& details)
{
    const auto screen = localPointToGlobal(details.localPosition);
    if (isInsertDrag(details))
    {
        const auto from = std::exchange(insertDrag, {});
        auto* strip = stripAt(screen);
        itemDragExit(details);
        if (strip == nullptr) return;
        const int at = strip->dropSlotAt(screen);
        const bool copy = juce::ModifierKeys::currentModifiers.isCommandDown();
        const auto result = session.transferEffect(from.track, from.slot, strip->identity(), at == Strip::instrumentSlot ? 0 : at, copy);
        if (result.failed() && onResult) onResult(result);
        changed();
        return;
    }
    const auto plugin = PluginList::pluginFor(details.description);
    const bool rack = PresetList::isPresetDrag(details.description);
    auto* strip = plugin || rack ? stripAt(screen) : nullptr;
    const int slot = strip != nullptr ? strip->dropSlotAt(screen) : Strip::noDrop;
    const bool overBank = bankView.getScreenBounds().contains(screen);
    itemDragExit(details);
    juce::String rackName;
    const auto rackPreset = rack ? PresetList::presetFor(details.description, &rackName) : juce::ValueTree();
    if (strip != nullptr)
    {
        const auto track = strip->identity();
        if (rack) { if (onRackPresetDropped) onRackPresetDropped(rackPreset, rackName, track, 0, {}); return; }
        if (plugin->isInstrument) { if (onInstrumentDropped) onInstrumentDropped(track, *plugin); return; }
        // An effect is a normal insert, before the insert it was dropped on, else last.
        const auto result = session.loadEffect(*plugin, track, slot == Strip::instrumentSlot ? -1 : slot);
        if (result.failed() && onResult) onResult(result);
        changed();
        return;
    }
    if (!overBank || (plugin && !plugin->isInstrument)) return;
    const auto [index, folder] = dropPlace(screen);
    if (rack) { if (onRackPresetDropped) onRackPresetDropped(rackPreset, rackName, {}, index, folder); return; }
    if (plugin)
    {
        const auto result = session.addInstrumentTrack(*plugin, index, folder);
        if (result.failed() && onResult) onResult(result);
        changed();
        return;
    }
    if (onTrackPresetDropped) onTrackPresetDropped(PresetList::presetFor(details.description), index, folder);
}

void Mixer::timerCallback()
{
    if (!isShowing()) return;
    for (auto* list : { &bank, &dock })
        for (auto& strip : *list) { strip->pollMeter(); strip->syncMode(); }
    // Model changes made elsewhere (undo, the inspector, the arrangement) converge here.
    if (++tick % 8 == 0) refresh();
}

std::vector<juce::ValueTree> Mixer::bankChannels() const
{
    std::vector<juce::ValueTree> result;
    for (const auto& strip : bank) if (strip->track.isValid()) result.push_back(strip->track);
    return result;
}

std::vector<juce::ValueTree> Mixer::dockChannels() const
{
    std::vector<juce::ValueTree> result;
    for (const auto& strip : dock) result.push_back(strip->track);
    return result;
}

juce::Component* Mixer::stripFor(const juce::ValueTree& track) const
{
    for (const auto* list : { &bank, &dock })
        for (const auto& strip : *list) if (strip->track == track) return strip.get();
    return nullptr;
}

int Mixer::sectionScrollRange() const
{
    return juce::jmax(0, juce::roundToInt(sectionScroll.getMaximumRangeLimit() - sectionScroll.getCurrentRangeSize()));
}
}
