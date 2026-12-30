#include "ArrangementTimeline.h"
#include "ArrangementHelpers.h"
#include "TrackIconPicker.h"
#include "InstrumentOutputsView.h"
#include "LinkedTrackViews.h"
#include "TrackIcons.h"

namespace composer
{
// D66: Takes (board "D66 · Comp gesture, menus and states"); the take's index is in the action. D76: an audio part's
// takes have no Edit take (they are edited on their lanes) and a linked part adds Unlink takes.
void Arrangement::addTakesMenu(juce::PopupMenu& menu, const juce::ValueTree& identity) const
{
    const int takes = session.partTakeCount(identity);
    if (takes < 2) return;
    const bool audio = session.isAudioTakePart(identity);
    menu.addSeparator();
    juce::PopupMenu sub;
    const auto withKey = [&](juce::PopupMenu& into, int action, const juce::String& label, int command, bool ticked = false, bool danger = false)
    {
        juce::PopupMenu::Item item(label);
        item.itemID = action;
        item.isTicked = ticked;
        item.isEnabled = !session.isRecording();
        if (danger) item.colour = palette::danger;
        if (commandShortcut && command != 0) item.shortcutKeyDescription = commandShortcut(command);
        into.addItem(std::move(item));
    };
    int trackIndex = 0;
    for (const auto& p : session.parts()) if (p.identity == identity) trackIndex = p.track;
    const auto track = session.trackIdentity(trackIndex);
    withKey(sub, takeActionLanes, "Show take lanes", command::takeLanes, session.takeLanesShown(track));
    sub.addSeparator();
    juce::PopupMenu whole, edit, copy, remove;
    for (int take = 0; take < takes; ++take)
    {
        const auto name = session.takeLaneName(track, take);
        withKey(whole, takeActionWhole + take, name, 0);
        withKey(edit, takeActionEdit + take, name, 0);
        withKey(copy, takeActionCopy + take, name, 0);
        withKey(remove, takeActionDelete + take, name, 0, false, true);
    }
    sub.addSubMenu("Use whole take", whole, !session.isRecording());
    if (!audio) sub.addSubMenu("Edit take", edit, !session.isRecording());
    sub.addSubMenu("Take to new track", copy, !session.isRecording());
    sub.addSubMenu("Delete take", remove, !session.isRecording());
    sub.addSeparator();
    withKey(sub, takeActionFlatten, "Flatten comp", command::takeFlatten);
    if (session.takeGroupSize(identity) > 0) withKey(sub, takeActionUnlink, "Unlink takes", command::takeUnlink);
    menu.addSubMenu("Takes", sub);
}
juce::PopupMenu Arrangement::partMenu(const juce::ValueTree& identity) const
{
    juce::PopupMenu menu;
    const auto addAction = [&](int action, const juce::String& label, bool enabled = true)
    {
        juce::PopupMenu::Item item(label);
        item.itemID = action;
        item.isEnabled = enabled;
        const int ids[] { 0, command::copy, command::openPart, command::duplicate, command::deleteSelection,
                          command::paste, command::renamePart, command::splitChordIntoTracks,
                          command::quantisePitchToScale, command::midiQuantize, command::midiHumanize,
                          command::midiTranspose, command::midiNoteOperator, command::midiStrum };
        item.shortcutKeyDescription = commandShortcut ? commandShortcut(ids[action]) : partShortcut(action).getTextDescriptionWithIcons();
        if (action == 4 && !commandShortcut)
            item.shortcutKeyDescription += " / " + juce::KeyPress(juce::KeyPress::deleteKey).getTextDescriptionWithIcons();
        menu.addItem(std::move(item));
    };
    // D106: Mute Part, ticked while the part is muted, under its registry id with its live binding.
    const auto addMuteItem = [&]
    {
        juce::PopupMenu::Item item("Mute Part");
        item.itemID = command::mutePart;
        item.isTicked = session.partMuted(identity);
        item.isEnabled = !commandEnabled || commandEnabled(command::mutePart);
        if (commandShortcut) item.shortcutKeyDescription = commandShortcut(command::mutePart);
        menu.addItem(std::move(item));
    };
    // D79: Split at Playhead and Glue Parts under their registry ids, with live bindings and availability.
    const auto addSplitGlue = [&]
    {
        menu.addSeparator();
        for (const auto& [id, label] : { std::pair { int(command::splitAtPlayhead), "Split at Playhead" }, std::pair { int(command::glueParts), "Glue Parts" } })
        {
            juce::PopupMenu::Item item(label);
            item.itemID = id;
            item.isEnabled = !commandEnabled || commandEnabled(id);
            // Without the registry (a bare arrangement), the default keys: Cmd+T and Cmd+J.
            item.shortcutKeyDescription = commandShortcut ? commandShortcut(id)
                : juce::KeyPress(id == command::glueParts ? 'J' : 'T', juce::ModifierKeys::commandModifier, 0).getTextDescriptionWithIcons();
            menu.addItem(std::move(item));
        }
        menu.addSeparator();
        // D82: Bounce in Place… and Bounce in Place Again, a group of their own.
        for (const auto& [id, label] : { std::pair { int(command::bounceInPlace), juce::String::fromUTF8("Bounce in Place\xe2\x80\xa6") },
                                         std::pair { int(command::bounceAgain), juce::String("Bounce in Place Again") } })
        {
            juce::PopupMenu::Item item(label);
            item.itemID = id;
            item.isEnabled = !commandEnabled || commandEnabled(id);
            // Without the registry (a bare arrangement), the default key: Ctrl+B.
            if (commandShortcut) item.shortcutKeyDescription = commandShortcut(id);
            else if (id == command::bounceInPlace) item.shortcutKeyDescription = juce::KeyPress('B', juce::ModifierKeys::ctrlModifier, 0).getTextDescriptionWithIcons();
            menu.addItem(std::move(item));
        }
        menu.addSeparator();
    };
    if (identity.isValid() && session.isAudioPart(identity))
    {
        // D05: an audio part has the arrangement's part actions only; no editor and no MIDI functions.
        addAction(1, "Copy");
        addAction(6, "Rename Part...");
        addAction(3, "Duplicate");
        addTakesMenu(menu, identity); // D76
        menu.addSeparator();
        addMuteItem();
        addSplitGlue();
        addAction(4, "Delete");
        {
            const auto audio = session.audioPart(identity);
            menu.addItem(showInBrowserAction, "Show in Browser", audio && audio->file.existsAsFile());
        }
        menu.addSeparator();
        // D70: the fade commands under their registry ids, with their live bindings and availability.
        const auto addCommand = [&](juce::PopupMenu& into, int id, const juce::String& label, bool ticked = false)
        {
            juce::PopupMenu::Item item(label);
            item.itemID = id;
            item.isTicked = ticked;
            item.isEnabled = !commandEnabled || commandEnabled(id);
            if (commandShortcut) item.shortcutKeyDescription = commandShortcut(id);
            into.addItem(std::move(item));
        };
        // D87 board 4: one scanned ARA plugin names the row; several open a submenu, the part's own ticked.
        {
            const auto plugins = session.araPlugins();
            const auto parts = session.selectedArrangementParts();
            if (plugins.size() <= 1)
                addCommand(menu, command::araEdit, plugins.empty() ? juce::String("Edit with ARA Plugin") : "Edit with " + plugins.front().name);
            else
            {
                juce::PopupMenu sub;
                const auto own = session.audioPart(identity);
                for (size_t i = 0; i < plugins.size(); ++i)
                {
                    juce::PopupMenu::Item item(plugins[i].name);
                    item.itemID = araPluginAction + static_cast<int>(i);
                    item.isTicked = own && own->araPlugin == plugins[i].name && own->araProblem.isEmpty();
                    item.isEnabled = session.canEditWithAra(parts, plugins[i].id);
                    sub.addItem(std::move(item));
                }
                menu.addSubMenu("Edit with ARA Plugin", sub, !commandEnabled || commandEnabled(command::araEdit));
            }
            // D123: on a track with an ARA slot, parts that do not follow it can (the item names no plugin).
            int partTrack = -1;
            for (const auto& p : session.parts()) if (p.identity == identity) partTrack = p.track;
            if (partTrack >= 0 && session.trackAra(session.trackIdentity(partTrack)).id.isNotEmpty())
                addCommand(menu, command::araFollowTrack, "Follow Track ARA");
            if (session.isAraPart(identity)) addCommand(menu, command::araOpenEditor, "Open ARA Editor"); // D123
            addCommand(menu, command::araRender, "Render ARA to Audio");
            addCommand(menu, command::araRemove, "Remove ARA");
            // D88 for an ARA plugin, which lives in no slot: the part stands for it.
            if (const auto own = session.audioPart(identity); own && own->araPlugin.isNotEmpty())
            {
                if (own->araProblem == "is quarantined") addCommand(menu, command::pluginReleaseQuarantined, "Release plugin from quarantine");
                else if (own->araProblem.isEmpty()) addCommand(menu, command::pluginQuarantine, "Quarantine plugin");
            }
            menu.addSeparator();
        }
        addCommand(menu, command::fadeInToPlayhead, "Fade In to Playhead");
        addCommand(menu, command::fadeOutFromPlayhead, "Fade Out from Playhead");
        addCommand(menu, command::crossfadeSelectedParts, "Crossfade Selected Parts");
        addCommand(menu, command::removeFades, "Remove Fades");
        menu.addSeparator();
        using Edge = ProjectSession::FadeEdge;
        using Shape = tracktion::AudioFadeCurve::Type;
        const auto selection = session.selectedArrangementParts();
        const auto shapes = [&](Edge edge, std::initializer_list<std::tuple<int, Shape, const char*>> rows)
        {
            juce::PopupMenu sub;
            const auto shared = session.audioFadeShape(selection, edge);
            for (const auto& [id, shape, name] : rows) addCommand(sub, id, name, shared == shape);
            return sub;
        };
        menu.addSubMenu("Fade In Shape", shapes(Edge::in, { { command::fadeInLinear, Shape::linear, "Linear" }, { command::fadeInConvex, Shape::convex, "Convex" },
                                                             { command::fadeInConcave, Shape::concave, "Concave" }, { command::fadeInSCurve, Shape::sCurve, "S-curve" } }),
                        session.hasAudioFade(selection, Edge::in));
        menu.addSubMenu("Fade Out Shape", shapes(Edge::out, { { command::fadeOutLinear, Shape::linear, "Linear" }, { command::fadeOutConvex, Shape::convex, "Convex" },
                                                               { command::fadeOutConcave, Shape::concave, "Concave" }, { command::fadeOutSCurve, Shape::sCurve, "S-curve" } }),
                        session.hasAudioFade(selection, Edge::out));
        menu.addSubMenu("Crossfade Shape", shapes(Edge::crossfade, { { command::crossfadeEqualPower, Shape::convex, "Equal Power" },
                                                                     { command::crossfadeEqualGain, Shape::linear, "Equal Gain" } }),
                        session.hasAudioFade(selection, Edge::crossfade));
        menu.addSeparator();
        addCommand(menu, command::resetStretch, "Reset Stretch"); // D71
        menu.addSubMenu("Stretch Mode", stretchModeMenu(), !commandEnabled || commandEnabled(command::stretchModeAuto)); // D75
        // D73 board 4: quantise in the audio editor.
        addCommand(menu, command::quantizeAudio, juce::String::fromUTF8("Quantize Audio…"));
        addCommand(menu, command::resetWarp, "Reset Warp");
        addCommand(menu, command::setGuidePart, "Guide Part", selectionIsGuide && selectionIsGuide()); // D73: ticked while every selected part guides
        menu.addSeparator();
        // D72 board 4: reverse, normalise, part gain and strip silence in their own group.
        addCommand(menu, command::reverseAudio, "Reverse");
        addCommand(menu, command::normaliseAudio, juce::String::fromUTF8("Normalise…"));
        addCommand(menu, command::resetPartGain, "Reset Part Gain");
        addCommand(menu, command::partGain, juce::String::fromUTF8("Part Gain…")); // D77
        addCommand(menu, command::resetGainCurve, "Reset Gain Curve");
        addCommand(menu, command::stripSilence, juce::String::fromUTF8("Strip Silence…"));
        addCommand(menu, command::separateStems, juce::String::fromUTF8("Separate Stems…")); // D146
        addCommand(menu, command::transcribeToMidi, juce::String::fromUTF8("Transcribe to MIDI…")); // D131
        addCommand(menu, command::orchestrate, juce::String::fromUTF8("Orchestrate…")); // D154
        menu.addSeparator();
    }
    else if (identity.isValid())
    {
        addAction(1, "Copy");
        addAction(2, "Open in Piano Roll");
        addAction(6, "Rename Part...");
        addAction(3, "Duplicate");
        addMuteItem();
        addSplitGlue();
        {
            juce::PopupMenu::Item item(juce::String::fromUTF8("Orchestrate…")); // D154
            item.itemID = command::orchestrate;
            item.isEnabled = !commandEnabled || commandEnabled(command::orchestrate);
            if (commandShortcut) item.shortcutKeyDescription = commandShortcut(command::orchestrate);
            menu.addItem(std::move(item));
        }
        addAction(7, juce::String::fromUTF8("Split chord into tracks…"),
                  !session.isRecording() && (!commandEnabled || commandEnabled(command::splitChordIntoTracks))); // D68
        addAction(8, "Quantise pitch to scale", !session.isRecording()); // D69
        // D102: the drawer's functions with its current values, on the part selection.
        menu.addSeparator();
        addAction(9, "Quantize", !session.isRecording());
        addAction(10, "Humanize", !session.isRecording());
        addAction(11, "Transpose", !session.isRecording());
        addAction(12, "Note operator", !session.isRecording());
        addAction(13, "Strum", !session.isRecording());
        {
            // D139: only for a transcription of this session whose analysis is kept.
            juce::PopupMenu::Item item(juce::String::fromUTF8("Adjust Transcription…"));
            item.itemID = command::adjustTranscription;
            item.isEnabled = !commandEnabled || commandEnabled(command::adjustTranscription);
            if (commandShortcut) item.shortcutKeyDescription = commandShortcut(command::adjustTranscription);
            menu.addItem(std::move(item));
        }
        addTakesMenu(menu, identity);
        menu.addSeparator();
        addAction(4, "Delete");
        menu.addSeparator();
    }
    addAction(5, "Paste", session.canPastePart() || session.canPasteRange() || session.canPasteTimeline());
    return menu;
}
juce::PopupMenu Arrangement::stretchModeMenu() const
{
    // D75 board 1: the selected plain parts' own mode is ticked (Auto when they have none); Auto names what it
    // resolves to; a selection whose parts differ ticks nothing.
    std::set<juce::String> own, follows;
    for (const auto& part : session.selectedArrangementParts())
        if (session.isAudioPart(part) && !session.isAraPart(part))
        {
            const auto mode = session.partStretchMode(part);
            own.insert(mode ? stretch::idOf(*mode) : juce::String());
            follows.insert(stretch::nameOf(session.effectiveTrackStretchMode(part.getParent())));
        }
    const auto shared = own.size() == 1 ? std::optional(*own.begin()) : std::nullopt;
    juce::PopupMenu modes;
    const auto row = [&](int id, const juce::String& label, bool ticked)
    {
        juce::PopupMenu::Item item(label);
        item.itemID = id;
        item.isTicked = ticked;
        item.isEnabled = !commandEnabled || commandEnabled(id);
        if (commandShortcut) item.shortcutKeyDescription = commandShortcut(id);
        modes.addItem(std::move(item));
    };
    row(command::stretchModeAuto, follows.size() == 1 ? "Auto (Track: " + *follows.begin() + ")" : juce::String("Auto (each track)"), shared && shared->isEmpty());
    modes.addSeparator();
    for (const auto mode : stretch::modes)
        row(command::stretchModePolyphonic + static_cast<int>(mode), stretch::nameOf(mode), shared && *shared == stretch::idOf(mode));
    return modes;
}
void Arrangement::showPartMenu(const juce::ValueTree& identity, const juce::ValueTree& track,
                               double start, juce::Point<int> position)
{
    timeline->cancel();
    if (identity.isValid())
    {
        if (!session.setActivePart(identity) && !session.selectPart(identity)) return;
        if (onChanged) onChanged();
    }
    auto menu = partMenu(identity);
    menu.setLookAndFeel(&getLookAndFeel());
    juce::Component::SafePointer<Arrangement> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({position.x, position.y, 1, 1}),
        [safe, identity, track, start](int result)
        {
            if (safe && result != 0) safe->performPartAction(result, identity, track, start);
        });
}
void Arrangement::performPartAction(int action, const juce::ValueTree& identity, const juce::ValueTree& track, double start)
{
    // Use captured identities, not a selection which may have changed while the menu was open.
    if (action == 1) apply(session.copyPart(identity));
    if (action == 2)
    {
        if (!session.setActivePart(identity) && !session.selectPart(identity)) { if (onError) onError("Part no longer exists."); return; }
        if (onChanged) onChanged();
        if (onOpenEditor) onOpenEditor();
    }
    if (action == 3) apply(session.duplicatePart(identity));
    // D46: deleting a part of a multi-selection deletes the whole selection in one undo step.
    if (action == 4)
        apply(session.isPartSelected(identity) && session.selectedArrangementParts().size() > 1 ? session.deleteParts(session.selectedArrangementParts())
                                                                                   : session.deletePart(identity));
    if (action == 6) renamePart(identity);
    if (action == 7 && onCommand) onCommand(command::splitChordIntoTracks); // D68: the selection showPartMenu made
    if (action == 8 && onCommand) onCommand(command::quantisePitchToScale); // D69
    // The audio part menu's registry rows: D70 fades, D71 Reset Stretch, D72 Reverse … Strip Silence (contiguous ids).
    if (action >= command::fadeInToPlayhead && action <= command::setGuidePart && onCommand) { onCommand(action); return; }
    if (action >= command::stretchModeAuto && action <= command::stretchModeTape && onCommand) { onCommand(action); return; } // D75
    if (action >= command::partGain && action <= command::resetGainCurve && onCommand) { onCommand(action); return; } // D77
    if ((action == command::pluginQuarantine || action == command::pluginReleaseQuarantined) && onCommand) { onCommand(action); return; }
    if ((action == command::araFollowTrack || action == command::araOpenEditor) && onCommand) { onCommand(action); return; } // D123
    if ((action == command::splitAtPlayhead || action == command::glueParts) && onCommand) { onCommand(action); return; } // D79
    if ((action == command::bounceInPlace || action == command::bounceAgain) && onCommand) { onCommand(action); return; } // D82
    if (action == command::orchestrate && onCommand) { onCommand(action); return; } // D154
    if ((action == command::separateStems || action == command::transcribeToMidi || action == command::adjustTranscription) && onCommand) { onCommand(action); return; } // D131, D139, D146
    if (action == showInBrowserAction)
    {
        if (const auto audio = session.audioPart(identity); audio && audio->file.existsAsFile() && onShowInBrowser)
            onShowInBrowser(audio->file);
        return;
    }
    if (action >= araPluginAction && action < araPluginAction + 256) // D87: the submenu's plugin rows
    {
        const auto plugins = session.araPlugins();
        if (const auto index = static_cast<size_t>(action - araPluginAction); index < plugins.size() && onEditWithAra) onEditWithAra(plugins[index].id);
        return;
    }
    if (action >= 9 && action <= 13 && onCommand) // D102
        onCommand(action == 9 ? command::midiQuantize : action == 10 ? command::midiHumanize
                  : action == 11 ? command::midiTranspose : action == 12 ? command::midiNoteOperator : command::midiStrum);
    // D66: the part menu's Takes entries act on that part alone.
    if (action == takeActionLanes) { session.setTakeLanesShown(track, !session.takeLanesShown(track)); refresh(); }
    if (action == takeActionFlatten) apply(session.flattenComp({ identity }));
    if (action == takeActionUnlink) apply(session.unlinkTakes({ identity })); // D76
    if (action >= takeActionWhole && action < takeActionWhole + 100) apply(session.useWholeTake({ identity }, action - takeActionWhole));
    if (action >= takeActionCopy && action < takeActionCopy + 100) apply(session.takeToNewTrack({ identity }, action - takeActionCopy));
    if (action >= takeActionDelete && action < takeActionDelete + 100) apply(session.deleteTake({ identity }, action - takeActionDelete));
    if (action >= takeActionEdit && action < takeActionEdit + 100) { editTake(identity, action - takeActionEdit); return; }
    if (action >= takeActionLanes) { refresh(); if (onChanged) onChanged(); }
    if (action == 5)
    {
        int index = 0;
        while (index < session.trackNames().size() && session.trackIdentity(index) != track) ++index;
        if (session.canPasteRange() || session.canPasteTimeline()) performRangeCommand(command::paste); // D112, D113: a copied range or stretch, at the playhead
        else apply(session.pastePart(index, start));
    }
}
juce::PopupMenu Arrangement::heightMenu(const juce::ValueTree& identity) const
{
    juce::PopupMenu menu;
    const int height = session.trackHeight(identity);
    for (int i = 0; i < static_cast<int>(trackHeight::presets.size()); ++i)
    {
        juce::PopupMenu::Item item(trackHeight::names[i]);
        item.itemID = command::trackHeightIds[static_cast<size_t>(i)];
        item.isEnabled = identity.isValid();
        item.isTicked = height == trackHeight::presets[i];
        if (commandShortcut) item.shortcutKeyDescription = commandShortcut(item.itemID);
        menu.addItem(std::move(item));
    }
    return menu;
}
void Arrangement::applyHeightCommand(int id, const std::vector<juce::ValueTree>& targets)
{
    // Every target track, in one undo step: a preset, or the next preset up or down from its own height.
    std::vector<std::pair<juce::ValueTree, int>> heights;
    for (const auto& target : targets)
    {
        if (!target.isValid()) continue;
        const int preset = command::trackHeightPresetIndex(id);
        heights.emplace_back(target, preset >= 0
            ? trackHeight::presets[static_cast<size_t>(preset)]
            : trackHeight::stepped(session.trackHeight(target), id == command::trackHeightIncrease));
    }
    if (!heights.empty()) apply(session.setTrackHeights(heights));
}
juce::PopupMenu Arrangement::trackMenu(const juce::ValueTree& identity) const
{
    // UI10 Fix 6: the one menu for a track (header or mixer strip), in sections; the header has no
    // overflow button. Every entry is a registry command with its live shortcut; on/off entries tick.
    juce::PopupMenu menu;
    const bool single = session.selectedTrackIdentities().size() == 1 && identity.isValid();
    const bool several = session.selectedTrackIdentities().size() > 1;
    const auto role = session.role(identity);
    const bool master = role == ProjectSession::TrackRole::master;
    const bool hybrid = role == ProjectSession::TrackRole::hybrid;
    const bool output = role == ProjectSession::TrackRole::output; // D150: it follows its instrument, so nothing that would part them
    // D100: MIDI-only and audio-only entries appear on their own kind only.
    const bool midiTrack = trackKind::isMidi(identity), audioTrack = trackKind::isAudio(identity);
    const bool recording = session.isRecording();
    const bool linked = session.isLinkedTrack(identity); // D151: it only sends MIDI, so nothing of an audio path is offered
    const auto addTo = [&](juce::PopupMenu& target, int id, const juce::String& label, bool enabled, bool ticked = false, juce::Colour colour = {})
    {
        juce::PopupMenu::Item item(label);
        item.itemID = id;
        item.isEnabled = enabled;
        item.isTicked = ticked;
        if (!colour.isTransparent()) item.colour = colour;
        // Rename and Delete carry the registry's shortcuts under their local menu ids.
        const int bound = id == 1 ? command::renameTrack : id == 2 ? command::deleteSelection : id;
        if (commandShortcut) item.shortcutKeyDescription = commandShortcut(bound);
        target.addItem(std::move(item));
    };
    const auto add = [&](int id, const juce::String& label, bool enabled, bool ticked = false, juce::Colour colour = {})
    { addTo(menu, id, label, enabled, ticked, colour); };

    menu.addSectionHeader(identity.isValid() ? session.trackName(identity) : juce::String("Track"));
    add(1, "Rename Track", single && !master);
    menu.addSubMenu("Track Height", heightMenu(identity));
    {
        juce::PopupMenu appearance;
        addTo(appearance, command::chooseTrackColour, several ? "Track Colours..." : "Track Colour...", identity.isValid());
        addTo(appearance, command::resetTrackColour, several ? "Reset Track Colours" : "Reset Track Colour", identity.isValid());
        addTo(appearance, command::randomTrackColours, several ? "Random Track Colours" : "Random Track Colour", identity.isValid());
        // D149: tracks that hold parts carry icons; FX returns, buses and the master do not.
        if (const auto targets = session.iconTargets(session.selectedTrackIdentities(), {}); identity.isValid() && hybrid)
        {
            appearance.addSeparator();
            addTo(appearance, command::chooseTrackIcon, juce::String::fromUTF8(several ? "Track Icons…" : "Track Icon…"), true);
            addTo(appearance, command::trackIconFromName, several ? "Track Icons from Names" : "Track Icon from Name", true);
            addTo(appearance, command::removeTrackIcon, several ? "Remove Track Icons" : "Remove Track Icon",
                  trackIcons::read(identity).isNotEmpty() || std::any_of(targets.begin(), targets.end(), [](const auto& t) { return trackIcons::read(t).isNotEmpty(); }));
        }
        menu.addSubMenu("Appearance", appearance);
    }
    if (!identity.isValid()) return menu;

    menu.addSectionHeader("Play and Record");
    add(command::trackMute, "Mute", true, session.trackMuted(identity));
    if (master) add(command::masterMono, "MONO Listening", true, session.masterMono());
    else add(command::trackSolo, "Solo", true, session.trackSoloed(identity));
    // D83: on every channel but the master; the clicked track, or every selected one when it is among them.
    if (!master && !output)
    {
        const bool off = session.disabledOwn(identity);
        add(command::toggleTrackEnabled, off ? (several ? "Enable Tracks" : "Enable Track") : (several ? "Disable Tracks" : "Disable Track"),
            session.disableRefusal(identity).isEmpty(), false);
    }
    if (hybrid)
    {
        add(command::trackArm, "Record Enable", !recording, session.recordArmed(identity));
        if (midiTrack) add(command::monitor, "MIDI Monitoring", !recording, session.monitoring(identity));
        else add(command::trackAudioMonitor, "Audio Monitoring", !recording, session.audioMonitoring(identity));
    }
    if (midiTrack || audioTrack)
        // D78 board 4: ticked = follows the Transpose lane; unticked plays as written.
        add(command::toggleFollowTransposition, "Follow Global Transposition", !recording, session.ownFollowsTransposition(identity));

    {
        juce::PopupMenu freezeRender;
        // D81: on tracks that hold parts, and (D150) on output channels, for their whole instrument.
        if (hybrid || output)
        {
            const bool frozen = session.trackFrozen(identity);
            addTo(freezeRender, command::toggleFreeze, frozen ? (several ? "Unfreeze Tracks" : "Unfreeze Track") : (several ? "Freeze Tracks" : "Freeze Track"),
                  !recording && (frozen || session.freezeRefusal(identity).isEmpty()), frozen);
        }
        if (hybrid)
        {
            // D82: the selected tracks' parts, whole.
            const bool bounceable = !recording && session.trackHasParts(identity);
            addTo(freezeRender, command::bounceInPlace, juce::String::fromUTF8("Bounce in Place\xe2\x80\xa6"), bounceable);
            addTo(freezeRender, command::bounceAgain, "Bounce in Place Again", bounceable && (!commandEnabled || commandEnabled(command::bounceAgain)));
            // D127: on two selected audio tracks.
            if (audioTrack) addTo(freezeRender, command::mergeMonoTracks, juce::String::fromUTF8("Merge Mono Tracks to Stereo\xe2\x80\xa6"),
                                  !commandEnabled || commandEnabled(command::mergeMonoTracks));
        }
        // D127: any channel but the master can be printed.
        if (!master && !linked) addTo(freezeRender, command::resampleSelected, juce::String::fromUTF8("Resample Selected Tracks\xe2\x80\xa6"),
                                      !commandEnabled || commandEnabled(command::resampleSelected));
        if (freezeRender.getNumItems() > 0) menu.addSubMenu("Freeze & Render", freezeRender);
    }
    if (midiTrack || audioTrack)
    {
        // D66: the track's record mode (Global follows the transport's) and its take lanes (D76: audio tracks too).
        juce::PopupMenu recTakes;
        juce::PopupMenu modes;
        const auto own = session.trackRecordMode(identity);
        for (const auto& [id, mode, label] : { std::tuple { command::trackRecordModeGlobal, std::optional<takes::Mode>(), "Global (" + takes::name(session.recordMode()) + ")" },
                                               std::tuple { command::trackRecordModeMerge, std::optional(takes::Mode::merge), juce::String("Merge") },
                                               std::tuple { command::trackRecordModeReplace, std::optional(takes::Mode::replace), juce::String("Replace") },
                                               std::tuple { command::trackRecordModeNewTake, std::optional(takes::Mode::newTake), juce::String("New take") } })
        {
            juce::PopupMenu::Item item(label);
            item.itemID = id;
            item.isTicked = own == mode;
            item.isEnabled = single && !recording;
            if (mode == takes::Mode::replace) item.colour = palette::danger;
            if (commandShortcut) item.shortcutKeyDescription = commandShortcut(id);
            modes.addItem(std::move(item));
            if (id == command::trackRecordModeGlobal) modes.addSeparator();
        }
        recTakes.addSubMenu("Record Mode: " + (own ? takes::name(*own) : juce::String("Global")), modes, !recording);
        // Always listed, so the take lanes are found before a track has two takes.
        const int takes = session.trackTakeCount(identity);
        addTo(recTakes, command::takeLanes, takes >= 2 ? "Show Take Lanes (" + juce::String(takes) + ")" : juce::String("Show Take Lanes"),
              takes >= 2, session.takeLanesShown(identity));
        addTo(recTakes, command::takeNew, "New Take", single && !recording && !session.partsWithTake(identity, -1).empty());
        menu.addSubMenu("Recording & Takes", recTakes);
    }
    if (hybrid && !linked)
    {
        juce::PopupMenu audioSub;
        // D05: audio files onto this track at the playhead (the command imports onto the selected track).
        addTo(audioSub, command::importAudio, juce::String::fromUTF8("Import Audio…"), single && !recording);
        // D75 board 2: the stretch mode the track's audio parts in Auto play with; Auto names the project's.
        juce::PopupMenu modes;
        const auto own = session.trackStretchMode(identity);
        const auto row = [&](int id, const juce::String& label, bool ticked)
        {
            juce::PopupMenu::Item item(label);
            item.itemID = id;
            item.isTicked = ticked;
            item.isEnabled = !recording;
            if (commandShortcut) item.shortcutKeyDescription = commandShortcut(id);
            modes.addItem(std::move(item));
        };
        row(command::trackStretchModeAuto, "Auto (Project: " + stretch::nameOf(session.projectStretchMode()) + ")", !own);
        modes.addSeparator();
        for (const auto mode : stretch::modes) row(command::trackStretchModePolyphonic + static_cast<int>(mode), stretch::nameOf(mode), own == mode);
        audioSub.addSubMenu("Default Stretch Mode", modes, !recording);
        menu.addSubMenu("Audio", audioSub);
    }
    if (midiTrack)
    {
        menu.addSectionHeader("Input");
        add(command::trackInput, "MIDI Input...", !recording);
    }
    else if (audioTrack)
    {
        menu.addSectionHeader("Input");
        add(command::trackAudioInput, "Audio Input: " + session.audioInputName(identity) + "...", !recording);
        add(command::audioInputGroups, "Configure Audio Input Groups...", !recording);
    }

    menu.addSectionHeader("Routing");
    // The master ends the mix: no sends, no instrument and no folders, only inserts and output.
    if (master)
    {
        add(command::trackEffect, "Master Audio Effects...", true);
        add(command::trackOutput, "Audio Output: " + session.audioOutputName(identity) + "...", true);
    }
    else
    {
        if (midiTrack) add(command::instruments, "Plugin: " + session.instrumentName(identity) + "...", true);
        if (!linked)
        {
            add(command::trackEffect, "Audio Effects...", true);
            add(command::trackSends, "Sends...", trackRole::acceptsSends(role) && !recording);
            add(command::trackBusOutput, "Output: " + session.audioOutputName(identity) + "...", true);
        }
        juce::PopupMenu routingLinks;
        if (midiTrack || output)
        {
            const auto text = [](const char* label, const juce::String& refusal) { return rowWithReason(juce::String::fromUTF8(label), refusal); };
            if (midiTrack) // D151
            {
                const auto refusal = session.linkRefusal(identity);
                const bool ready = single && refusal.isEmpty();
                addTo(routingLinks, command::linkInstrument, text("Play Another Track's Instrument\xe2\x80\xa6", refusal), ready);
                if (linked)
                {
                    addTo(routingLinks, command::linkedChannel, text("Set Linked MIDI Channel\xe2\x80\xa6", refusal), ready);
                    addTo(routingLinks, command::unlinkInstrument, text("Unlink Instrument", refusal), ready, false, palette::danger);
                }
            }
            if (!linked)
            {
                const auto refusal = session.addLinkedRefusal(identity);
                addTo(routingLinks, command::addLinkedTracks, text("Add Linked MIDI Tracks\xe2\x80\xa6", refusal), single && refusal.isEmpty());
            }
        }
        if ((midiTrack && !linked) || output)
        {
            const auto refusal = session.instrumentOutputs(identity).refusal;
            addTo(routingLinks, command::instrumentOutputs, instrumentOutputsLabel(refusal), single && refusal.isEmpty());
            if (const auto owner = output ? session.outputInstrument(identity) : identity; !session.outputChannels(owner).empty())
                addTo(routingLinks, command::toggleOutputChannels, session.outputsOpen(owner) ? "Hide Output Channels" : "Show Output Channels", true);
        }
        if (!linked)
        {
            if (routingLinks.getNumItems() > 0) routingLinks.addSeparator();
            if (hybrid) addTo(routingLinks, command::trackOutput, "Audio Interface Output...", true);
            // D93: the Tracks-menu actions on the clicked selection, one undo step each.
            addTo(routingLinks, command::routeSelectionToNewBus, several ? "Route Selected to New Bus" : "Route to New Bus", !recording);
            addTo(routingLinks, command::sendSelectionToNewFx, several ? "Send Selected to New FX Track" : "Send to New FX Track",
                  trackRole::acceptsSends(role) && !recording);
        }
        if (routingLinks.getNumItems() > 0) menu.addSubMenu("Routing & Links", routingLinks);
    }

    // Deleting the master is never offered: it is the document's fixed output stage.
    if (master) return menu;
    if (output)
    {
        menu.addSeparator();
        add(command::removeOutputChannel, several ? "Remove Output Channels" : "Remove Output Channel", !recording, false, palette::danger);
        return menu;
    }
    menu.addSeparator();
    if (midiTrack)
    {
        juce::PopupMenu editing;
        addTo(editing, command::inlineEditing, "Inline Note Editing", true, session.inlineEditing(identity));
        addTo(editing, command::inlineVelocityLane, "Inline Velocity Lane", session.inlineEditing(identity), session.inlineVelocityLane(identity));
        menu.addSubMenu("Inline Editing", editing);
    }
    {
        juce::PopupMenu organise;
        addTo(organise, command::saveTrackPreset, juce::String::fromUTF8("Save Track as Preset…"), single);
        addTo(organise, command::hideSelectedTracks, several ? "Hide Selected Tracks" : "Hide Track", true);
        addTo(organise, command::pinToTop, session.pinnedTop(identity) ? "Unpin from Top" : "Pin to Top",
              !trackRole::isPinned(role) && session.trackFolder(identity).isEmpty());
        addTo(organise, command::newFolder, "Group in New Folder", !trackRole::isPinned(role));
        addTo(organise, command::moveFolderMembership, "Move to Folder...", !trackRole::isPinned(role));
        menu.addSubMenu("Organise", organise);
    }
    menu.addSeparator();
    add(2, several ? "Delete Selected Tracks" : "Delete Track", true, false, palette::danger);
    return menu;
}
void Arrangement::showTrackMenu(const juce::ValueTree& identity, juce::Point<int> position)
{
    timeline->cancel();
    auto targets = session.selectedTrackIdentities();
    if (std::find(targets.begin(), targets.end(), identity) == targets.end())
    {
        for (int i = 0; i < session.trackNames().size(); ++i)
            if (session.trackIdentity(i) == identity) { session.selectTrack(i); break; }
        targets = {identity};
        if (onChanged) onChanged();
    }
    auto menu = trackMenu(identity);
    menu.setLookAndFeel(&getLookAndFeel());
    juce::Component::SafePointer<Arrangement> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({position.x, position.y, 1, 1}),
        [safe, identity, targets](int result)
        {
            if (!safe) return;
            if (result == 1 && targets.size() == 1) safe->renameTrack(identity);
            if (result == 2) safe->confirmDeleteTracks(targets);
            if (result == command::chooseTrackColour) safe->chooseTrackColours(targets);
            if (result == command::resetTrackColour) safe->apply(safe->session.resetTrackColours(targets));
            if (result == command::randomTrackColours) safe->apply(safe->session.randomiseTrackColours(targets));
            const bool icon = result == command::chooseTrackIcon || result == command::trackIconFromName || result == command::removeTrackIcon;
            if (icon) safe->iconCommand(result, safe->session.iconTargets(targets, {}));
            if (command::trackHeightPresetIndex(result) >= 0)
                safe->applyHeightCommand(result, targets);
            // Every other entry is a registry command on the clicked track.
            const bool local = result <= 2 || result == command::chooseTrackColour || result == command::resetTrackColour
                            || result == command::randomTrackColours || icon || command::trackHeightPresetIndex(result) >= 0;
            if (!local && safe->onTrackCommand) safe->onTrackCommand(result, identity);
        });
}
void Arrangement::confirmDeleteTracks(const std::vector<juce::ValueTree>& targets)
{
    if (targets.empty()) return;
    // The master is never a delete target: selection, Delete and the context menu all skip it.
    std::vector<juce::ValueTree> deletable;
    for (const auto& identity : targets)
        if (session.role(identity) != ProjectSession::TrackRole::master) deletable.push_back(identity);
    if (deletable.empty()) return;
    // Ignore repeated Delete while the captured batch is awaiting confirmation.
    if (awaitingTrackDeletion) return;
    const bool populated = std::any_of(deletable.begin(), deletable.end(),
        [this](const auto& identity) { return session.trackHasParts(identity); });
    if (!populated)
    {
        const auto result = session.deleteTracks(deletable);
        if (result.wasOk()) { if (onChanged) onChanged(); }
        else confirmDisconnectAndDelete(deletable, result.getErrorMessage());
        return;
    }
    juce::StringArray names;
    for (const auto& identity : deletable) names.add(session.trackName(identity));
    const bool multiple = deletable.size() > 1;
    juce::Component::SafePointer<Arrangement> safe(this);
    awaitingTrackDeletion = true;
    deleteConfirmation = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle(multiple ? "Delete tracks?" : "Delete track?")
        .withMessage("Delete " + names.joinIntoString(", ") + " and all their parts? This can be undone.")
        .withAssociatedComponent(this).withButton("Cancel", 0).withButton(multiple ? "Delete tracks" : "Delete track", 1),
        [safe, deletable](int result)
        {
            if (!safe) return;
            safe->awaitingTrackDeletion = false;
            if (result != 1) return;
            const auto deleted = safe->session.deleteTracks(deletable);
            if (deleted.wasOk()) { if (safe->onChanged) safe->onChanged(); }
            else safe->confirmDisconnectAndDelete(deletable, deleted.getErrorMessage());
        });
}
void Arrangement::confirmDisconnectAndDelete(const std::vector<juce::ValueTree>& targets, juce::String message)
{
    // Incoming routes are never cut silently: the user confirms the explicit disconnect.
    if (awaitingTrackDeletion) return;
    awaitingTrackDeletion = true;
    juce::Component::SafePointer<Arrangement> safe(this);
    deleteConfirmation = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle("Disconnect and delete?")
        .withMessage(message + "\n\nDisconnect those routes and delete the channel? This can be undone.")
        .withAssociatedComponent(this).withButton("Cancel", 0).withButton("Disconnect and delete", 1),
        [safe, targets](int result)
        {
            if (!safe) return;
            safe->awaitingTrackDeletion = false;
            if (result == 1) safe->apply(safe->session.deleteTracks(targets, true));
        });
}
void Arrangement::renameFolder(const juce::String& id)
{
    if (session.folder(id).id.isEmpty()) return;
    session.selectFolder(id);
    timeline->beginFolderRename(id);
}
juce::PopupMenu Arrangement::folderMenu(const juce::String& id) const
{
    juce::PopupMenu menu;
    const auto info = session.folder(id);
    if (info.id.isEmpty()) return menu;
    const auto add = [&](int commandID, juce::String label, bool enabled = true, bool ticked = false)
    {
        juce::PopupMenu::Item item(label);
        item.itemID = commandID;
        item.isEnabled = enabled;
        item.isTicked = ticked;
        if (commandShortcut) item.shortcutKeyDescription = commandShortcut(commandID);
        menu.addItem(std::move(item));
    };
    menu.addSectionHeader(info.name + (info.hasBus() ? " — bus folder" : " — visual folder"));
    menu.addItem(1, "Rename Folder...");
    menu.addItem(2, "Move Selected Tracks Into This Folder", !session.selectedTrackIdentities().empty());
    // Colours are chosen with the shared picker, never from a fixed list.
    menu.addItem(3, "Folder Colour...");
    menu.addItem(4, "Reset Folder Colour", info.colour.getAlpha() > 0);
    menu.addSeparator();
    add(command::chooseTrackIcon, juce::String::fromUTF8("Folder Icon…"));
    add(command::trackIconFromName, "Folder Icon from Name");
    add(command::removeTrackIcon, "Remove Folder Icon", info.icon.isNotEmpty());
    menu.addSeparator();
    add(command::toggleFolder, session.folderCollapsed(id) ? "Expand Folder" : "Collapse Folder");
    add(command::pinToTop, session.folderPinnedTop(id) ? "Unpin Folder from Top" : "Pin Folder to Top", info.parent.isEmpty());
    add(command::moveFolderMembership, "Move Selected Tracks Into This Folder");
    add(command::folderToBus, "Convert to Bus Folder", !info.hasBus());
    add(command::folderToVisual, "Convert to Visual Folder", info.hasBus());
    add(command::saveTrackPreset, juce::String::fromUTF8("Save Folder as Preset…"));
    // D78: its members follow the global transposition unless the folder (or one around it) plays as written.
    {
        juce::PopupMenu::Item item("Follow Global Transposition");
        item.itemID = 5;
        item.isTicked = session.ownFolderFollowsTransposition(id);
        item.isEnabled = !session.isRecording();
        if (commandShortcut) item.shortcutKeyDescription = commandShortcut(command::toggleFollowTransposition);
        menu.addItem(std::move(item));
    }
    // D83: the folder and every track in it.
    {
        const bool off = session.folderDisabled(id);
        juce::PopupMenu::Item item(off ? "Enable Folder" : "Disable Folder");
        item.itemID = 6;
        item.isEnabled = !session.isRecording() && session.folderDisablingParent(id).isEmpty();
        if (commandShortcut) item.shortcutKeyDescription = commandShortcut(command::toggleTrackEnabled);
        menu.addItem(std::move(item));
    }
    const auto allFolders = session.folders();
    const bool hasChildren = !session.folderTracks(id).empty()
        || std::any_of(allFolders.begin(), allFolders.end(), [&](const auto& f) { return f.parent == id; });
    menu.addSeparator();
    if (hasChildren)
    {
        add(command::unfoldFolder, "Remove Folder (Keep Tracks)");
        add(command::deleteFolder, "Delete Folder and Tracks...");
    }
    else
    {
        add(command::deleteFolder, "Delete Folder");
    }
    return menu;
}
void Arrangement::showFolderMenu(const juce::String& id, juce::Point<int> position)
{
    timeline->cancel();
    session.selectFolder(id);
    if (const auto info = session.folder(id); info.hasBus())
        for (int i = 0; i < session.trackNames().size(); ++i)
            if (session.trackIdentity(i) == info.bus) session.selectTrack(i);
    session.selectFolder(id);
    if (onChanged) onChanged();
    auto menu = folderMenu(id);
    menu.setLookAndFeel(&getLookAndFeel());
    juce::Component::SafePointer<Arrangement> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({position.x, position.y, 1, 1}),
        [safe, id](int result)
        {
            if (!safe || result == 0) return;
            if (result == 1) { safe->renameFolder(id); return; }
            if (result == 2)
            {
                safe->apply(safe->session.moveTracksToFolder(safe->session.selectedTrackIdentities(), id));
                safe->session.selectFolder(id);
                return;
            }
            if (result == 3)
            {
                const auto initial = safe->session.folder(id).colour;
                safe->chooseColour("Folder", initial.getAlpha() > 0 ? initial : safe->session.trackColour({}),
                    [safe, id](juce::Colour colour) { if (safe) safe->apply(safe->session.setFolderColour(id, colour)); });
                return;
            }
            if (result == 4) { safe->apply(safe->session.setFolderColour(id, juce::Colours::transparentBlack)); return; }
            if (result == 5) { safe->apply(safe->session.setFollowsTransposition({}, { id }, !safe->session.ownFolderFollowsTransposition(id))); return; }
            if (result == 6) { safe->apply(safe->session.setTracksDisabled({}, { id }, !safe->session.folderDisabled(id))); return; }
            safe->performFolderCommand(result);
        });
}
void Arrangement::confirmFolderDecision(const juce::String& id, const juce::String& title, const juce::String& message,
                                        const juce::String& action, std::function<void(const juce::String&)> run)
{
    if (awaitingFolderDecision) return;
    awaitingFolderDecision = true;
    juce::Component::SafePointer<Arrangement> safe(this);
    folderConfirmation = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle(title).withMessage(message)
        .withAssociatedComponent(this).withButton("Cancel", 0).withButton(action, 1),
        [safe, id, run](int result)
        {
            if (!safe) return;
            safe->awaitingFolderDecision = false;
            if (result == 1 && run) run(id);
        });
}
// D54: every channel with a tick when shown, then the presets. A click toggles one channel.
void Arrangement::showVisibilityMenu()
{
    juce::PopupMenu menu;
    menu.setLookAndFeel(&getLookAndFeel());
    const auto shortcut = [this](int id) { return commandShortcut ? commandShortcut(id) : juce::String(); };
    menu.addSectionHeader("Shown tracks");
    for (int i = 0; i < session.trackNames().size(); ++i)
    {
        const auto identity = session.trackIdentity(i);
        menu.addItem(1000 + i, session.trackName(identity), true, !session.trackHidden(identity));
    }
    menu.addSeparator();
    juce::PopupMenu::Item all("Show All Tracks");
    all.itemID = command::showAllTracks;
    all.shortcutKeyDescription = shortcut(command::showAllTracks);
    menu.addItem(std::move(all));
    juce::PopupMenu recall;
    const auto presets = session.viewPresets();
    for (int slot = 1; slot <= ProjectSession::viewPresetCount; ++slot)
    {
        const auto found = std::find_if(presets.begin(), presets.end(), [slot](const auto& p) { return p.slot == slot; });
        juce::PopupMenu::Item item(juce::String(slot) + ": " + (found != presets.end() ? found->name : juce::String("(empty)")));
        item.itemID = command::recallViewPreset1 + slot - 1;
        item.isEnabled = found != presets.end();
        item.shortcutKeyDescription = shortcut(item.itemID);
        recall.addItem(std::move(item));
    }
    menu.addSubMenu("Recall View Preset", recall);
    juce::PopupMenu::Item save("Save View Preset...");
    save.itemID = command::saveViewPreset;
    save.shortcutKeyDescription = shortcut(command::saveViewPreset);
    menu.addItem(std::move(save));
    juce::Component::SafePointer<Arrangement> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(),
        [safe](int result)
        {
            if (!safe || result == 0) return;
            if (result >= 1000)
            {
                const auto identity = safe->session.trackIdentity(result - 1000);
                if (identity.isValid()) safe->apply(safe->session.setTracksHidden({ identity }, !safe->session.trackHidden(identity)));
                return;
            }
            if (safe->onCommand) safe->onCommand(result);
        });
}
void Arrangement::showSavePresetMenu()
{
    juce::PopupMenu menu;
    menu.setLookAndFeel(&getLookAndFeel());
    menu.addSectionHeader("Save the shown tracks and folder states to");
    const auto presets = session.viewPresets();
    for (int slot = 1; slot <= ProjectSession::viewPresetCount; ++slot)
    {
        const auto found = std::find_if(presets.begin(), presets.end(), [slot](const auto& p) { return p.slot == slot; });
        menu.addItem(slot, juce::String(slot) + ": " + (found != presets.end() ? found->name + " (replace)" : juce::String("(empty)")));
    }
    juce::Component::SafePointer<Arrangement> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(), [safe, presets](int slot)
    {
        if (!safe || slot == 0) return;
        const auto found = std::find_if(presets.begin(), presets.end(), [slot](const auto& p) { return p.slot == slot; });
        safe->folderConfirmation = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle("Save view preset " + juce::String(slot))
            .withMessage("Name this view.").withAssociatedComponent(safe.getComponent())
            .withTextField("name", "Name", found != presets.end() ? found->name : "View " + juce::String(slot))
            .withButton("Save", 1).withButton("Cancel", 0),
            [safe, slot](const style::Dialog::Answer& answer)
            {
                if (safe && answer.result == 1) safe->apply(safe->session.saveViewPreset(slot, answer.text("name")));
            });
    });
}
void Arrangement::togglePinTop()
{
    // A selected folder row pins the folder; otherwise the selected root channels.
    if (const auto folder = session.selectedFolder(); folder.isNotEmpty())
    {
        apply(session.setPinnedTop({}, { folder }, !session.folderPinnedTop(folder)));
        return;
    }
    const auto tracks = session.selectedTrackIdentities();
    if (!tracks.empty()) apply(session.setPinnedTop(tracks, {}, !session.pinnedTop(tracks.front())));
}
void Arrangement::performFolderCommand(int id)
{
    const auto target = session.folderTarget();
    switch (id)
    {
        case command::pinToTop: togglePinTop(); return;
        case command::chooseTrackIcon:
        case command::trackIconFromName:
        case command::removeTrackIcon: iconCommand(id, selectedIconTargets()); return;
        // D94: the folder stays selected, so the command saves it with its tracks.
        case command::saveTrackPreset: if (onCommand) onCommand(id); return;
        case command::newFolder:
        {
            const auto members = groupTracksForNewFolder ? session.selectedTrackIdentities() : std::vector<juce::ValueTree>{};
            apply(session.createFolder("Folder " + juce::String(session.folders().size() + 1), members));
            return;
        }
        case command::moveFolderMembership:
        {
            // The membership menu lists "no folder" plus every folder; a bus folder also
            // re-routes the moved channels, which the session performs in one transaction.
            juce::PopupMenu menu;
            menu.setLookAndFeel(&getLookAndFeel());
            menu.addSectionHeader("Move " + juce::String(session.selectedTrackIdentities().size()) + " selected channel(s)");
            menu.addItem(1, "No Folder (keep routing)", !session.folderTarget().isEmpty());
            const auto folders = session.folders();
            for (size_t i = 0; i < folders.size(); ++i)
                menu.addItem(static_cast<int>(i) + 10,
                    folders[i].name + (folders[i].hasBus() ? " (bus folder)" : " (visual folder)"),
                    !session.selectedTrackIdentities().empty());
            juce::Component::SafePointer<Arrangement> safe(this);
            const auto members = session.selectedTrackIdentities();
            menu.showMenuAsync(menuAnchor::options(nullptr),
                [safe, members, folders](int result)
                {
                    if (!safe || result == 0) return;
                    const juce::String target = result == 1 ? juce::String()
                        : juce::isPositiveAndBelow(result - 10, static_cast<int>(folders.size()))
                            ? folders[static_cast<size_t>(result - 10)].id : juce::String();
                    safe->apply(safe->session.moveTracksToFolder(members, target));
                });
            return;
        }
        case command::toggleFolder:
        {
            if (target.isEmpty()) { if (onError) onError("Select a folder or a channel inside one."); return; }
            session.setFolderCollapsed(target, !session.folderCollapsed(target));
            session.selectFolder(target);
            if (onChanged) onChanged();
            return;
        }
        case command::folderToBus:
        {
            if (target.isEmpty()) { if (onError) onError("Select a folder to convert."); return; }
            const auto info = session.folder(target);
            if (info.id.isEmpty()) { if (onError) onError("Folder no longer exists."); return; }
            if (info.hasBus()) { if (onError) onError("This folder is already a bus folder."); return; }
            confirmFolderDecision(target, "Convert folder to bus?",
                session.folderOutputPreview(target) + "\n\nSends and effect state are preserved; the conversion is undoable.",
                "Convert to bus", [safe = juce::Component::SafePointer<Arrangement>(this)](const juce::String& id)
                {
                    if (!safe) return;
                    safe->apply(safe->session.convertFolderToBus(id));
                    safe->session.selectFolder(id);
                });
            return;
        }
        case command::folderToVisual:
        {
            if (target.isEmpty()) { if (onError) onError("Select a bus folder to convert."); return; }
            const auto info = session.folder(target);
            if (!info.hasBus()) { if (onError) onError("This folder is already visual-only."); return; }
            const auto conflicts = session.folderConversionConflicts(target);
            if (conflicts.isNotEmpty())
            {
                if (onError) onError("Conversion back needs explicit handling:\n" + conflicts);
                return;
            }
            confirmFolderDecision(target, "Convert bus folder to visual?",
                "Member outputs return to the routing they had before the conversion and the folder bus channel is removed.\n\n"
                + session.folderOutputPreview(target).replace("Bus \"", "the previous output of \""),
                "Convert to visual", [safe = juce::Component::SafePointer<Arrangement>(this)](const juce::String& id)
                {
                    if (!safe) return;
                    safe->apply(safe->session.convertFolderToVisual(id));
                    safe->session.selectFolder(id);
                });
            return;
        }
        case command::unfoldFolder:
        {
            if (target.isEmpty()) { if (onError) onError("Select a folder to remove."); return; }
            confirmFolderDecision(target, "Remove folder?",
                "The folder is removed and its channels are kept, in their current order and routing.",
                "Remove folder", [safe = juce::Component::SafePointer<Arrangement>(this)](const juce::String& id)
                { if (safe) safe->apply(safe->session.removeFolder(id)); });
            return;
        }
        case command::deleteFolder:
        {
            if (target.isEmpty()) { if (onError) onError("Select a folder to delete."); return; }
            const auto info = session.folder(target);
            const auto allFolders = session.folders();
            const bool hasChildren = !session.folderTracks(target).empty()
                || std::any_of(allFolders.begin(), allFolders.end(), [&](const auto& f) { return f.parent == target; });
            if (!hasChildren && !info.hasBus())
            {
                apply(session.removeFolder(target));
                return;
            }
            juce::StringArray names;
            for (const auto& identity : session.folderTracks(target)) names.add(session.trackName(identity));
            confirmFolderDecision(target, "Delete folder and its channels?",
                "This deletes the folder and " + juce::String(names.size()) + " channel(s)"
                + (names.isEmpty() ? juce::String() : ": " + names.joinIntoString(", "))
                + ". Incoming routes are disconnected. This can be undone.",
                "Delete folder and channels", [safe = juce::Component::SafePointer<Arrangement>(this)](const juce::String& id)
                { if (safe) safe->apply(safe->session.deleteFolderWithContents(id)); });
            return;
        }
        default: break;
    }
}
void Arrangement::renameTrack(const juce::ValueTree& identity)
{
    timeline->beginRename(identity);
}
void Arrangement::renamePart(const juce::ValueTree& identity)
{
    timeline->beginPartRename(identity);
}
void Arrangement::chooseColour(const juce::String& what, juce::Colour initial, std::function<void(juce::Colour)> applyColour)
{
    if (colourDialog) return;
    timeline->cancel();
    auto* chooser = new ColourPicker(what, initial, session.favouriteColours());
    chooser->onFavouritesChanged = [this](const std::vector<juce::Colour>& colours) { session.setFavouriteColours(colours); };
    chooser->onApply = [this](juce::Colour colour) { confirmColour(colour); };
    chooser->onCancel = [this] { cancelColour(); };
    auto* window = new ColourDialogWindow(*this, what + " Colour", palette::background);
    window->setUsingNativeTitleBar(true);
    window->setResizable(true, false);
    window->setContentOwned(chooser, true);
    window->setAssociatedComponent(this);
    window->centreAroundComponent(this, 470, 400);
    window->setVisible(true);
    colourDialog.reset(window);
    colourApply = std::move(applyColour);
}
std::vector<juce::ValueTree> Arrangement::selectedIconTargets() const
{
    if (const auto folder = session.selectedFolder(); folder.isNotEmpty()) return session.iconTargets({}, folder);
    const auto& selected = session.selectedTrackIdentities();
    return session.iconTargets(selected.empty() ? std::vector<juce::ValueTree> { session.selectedTrackIdentity() } : selected, {});
}
void Arrangement::chooseIconFor(const juce::ValueTree& track, juce::Rectangle<int> anchor)
{
    const auto& selected = session.selectedTrackIdentities();
    const bool among = std::find(selected.begin(), selected.end(), track) != selected.end();
    iconCommand(command::chooseTrackIcon, session.iconTargets(among ? selected : std::vector<juce::ValueTree> { track }, {}), anchor);
}
void Arrangement::iconCommand(int id, std::vector<juce::ValueTree> targets, std::optional<juce::Rectangle<int>> anchor)
{
    if (targets.empty()) { if (onError) onError("Select a MIDI or audio track, or a folder."); return; }
    if (id == command::removeTrackIcon) { apply(session.setTrackIcons(targets, std::vector<juce::String>(targets.size()))); return; }
    const auto nameOf = [](const juce::ValueTree& target) { return target[tracktion::IDs::name].toString(); };
    if (id == command::trackIconFromName)
    {
        std::vector<juce::String> icons;
        int unknown = 0;
        for (const auto& target : targets)
        {
            const auto icon = style::trackIcon::fromName(target.hasType(trackFolder::folder) ? nameOf(target) : session.trackName(target));
            if (icon.isEmpty()) ++unknown;
            icons.push_back(icon.isEmpty() ? trackIcons::read(target) : icon);
        }
        apply(session.setTrackIcons(targets, icons));
        const auto count = [](int n, const char* one, const char* many) { return juce::String(n) + " " + (n == 1 ? one : many); };
        const int known = static_cast<int>(targets.size()) - unknown;
        if (onStatus)
            onStatus(known == 0 ? targets.size() == 1 ? juce::String("No icon matches this name.") : juce::String("No icon matches these names.")
                                : "Icon set from " + count(known, "name", "names") + (unknown > 0 ? "; " + count(unknown, "name", "names") + " not recognised." : "."));
        return;
    }
    if (iconPicker != nullptr) return;
    timeline->cancel();
    auto shared = trackIcons::read(targets.front());
    for (const auto& target : targets) if (trackIcons::read(target) != shared) shared.clear();
    const bool folder = targets.front().hasType(trackFolder::folder);
    auto picker = std::make_unique<TrackIconPicker>(targets.size() > 1 ? juce::String(targets.size()) + " tracks"
                                                    : folder ? nameOf(targets.front()) : session.trackName(targets.front()), shared);
    juce::Component::SafePointer<Arrangement> safe(this);
    picker->onChoose = [safe, targets](const juce::String& icon)
    {
        if (safe) safe->apply(safe->session.setTrackIcons(targets, std::vector<juce::String>(targets.size(), icon)));
    };
    picker->onFromName = [safe, targets] { if (safe) safe->iconCommand(command::trackIconFromName, targets); };
    iconPicker = picker.get();
    if (!anchor) anchor = timeline->headerIconScreenArea(targets.front());
    auto& box = juce::CallOutBox::launchAsynchronously(std::move(picker), anchor.value_or(getScreenBounds().withSizeKeepingCentre(1, 1)), nullptr);
    box.setLookAndFeel(&getLookAndFeel());
}
void Arrangement::chooseTrackColour(const juce::ValueTree& identity)
{
    if (!identity.isValid()) return;
    // The track header and all its parts use the chosen colour.
    chooseColour("Track", session.trackColour(identity), [this, identity](juce::Colour colour)
    { apply(session.setTrackColour(identity, colour)); });
}
void Arrangement::chooseTrackColours(const std::vector<juce::ValueTree>& identities)
{
    if (identities.empty()) return;
    chooseColour("Tracks", session.trackColour(identities.front()), [this, identities](juce::Colour colour)
    { apply(session.setTrackColours(identities, colour)); });
}
void Arrangement::confirmColour(const juce::Colour& colour)
{
    const auto applyColour = std::exchange(colourApply, {});
    cancelColour();
    if (applyColour) applyColour(colour);
}
void Arrangement::cancelColour()
{
    colourApply = {};
    if (colourDialog)
    {
        colourDialog->setVisible(false);
        colourDialog.reset();
    }
}
}
