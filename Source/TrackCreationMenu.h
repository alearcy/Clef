#pragma once
#include "Commands.h"

namespace composer::trackCreationMenu
{
// D100: the track creation commands, shared by the Tracks band's "+" (D101) and the empty-space
// context menu of the sequencer track column and of the mixer. Every row is a registry command with
// its live binding. The empty-space menu adds New Folder (the folder command, on the selection) and
// Import Audio… (D05), and separates the musical kinds from the routing channels.
// D110: `presets` is the track presets by category (a submenu after the creation kinds); null leaves it out.
inline juce::PopupMenu build(const std::function<juce::String(int)>& shortcut, bool emptySpace,
                             const std::function<bool(int)>& enabled = {}, const juce::PopupMenu* presets = nullptr)
{
    juce::PopupMenu menu;
    const auto add = [&](int id, const juce::String& label)
    {
        juce::PopupMenu::Item item(label);
        item.itemID = id;
        item.isEnabled = !enabled || enabled(id);
        if (shortcut) item.shortcutKeyDescription = shortcut(id);
        menu.addItem(std::move(item));
    };
    add(command::addTrack, "New MIDI Track");
    add(command::addAudioTrack, "New Audio Track");
    if (emptySpace) menu.addSeparator();
    add(command::addFxTrack, "New FX Track");
    add(command::addBusTrack, "New Bus Track");
    add(command::newFolder, "New Folder");
    menu.addSeparator();
    if (presets != nullptr) menu.addSubMenu(juce::String::fromUTF8("New from Track Preset"), *presets);
    add(command::addMultipleTracks, juce::String::fromUTF8("Add Multiple Tracks\xe2\x80\xa6"));
    // D05: the empty-space menu also imports audio; with no track selected each file gets a new audio track.
    if (emptySpace)
    {
        menu.addSeparator();
        add(command::importAudio, juce::String::fromUTF8("Import Audio\xe2\x80\xa6"));
    }
    return menu;
}
}
