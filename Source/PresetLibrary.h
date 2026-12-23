#pragma once
#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>
#include <vector>
#include "DocumentXml.h"

// D59.5, D94: a preset library on disk. A category is a folder of the library root, a preset one file
// (the preset tree as XML: .composerrack for racks, .composertrack for tracks) in one category, so the
// Finder sees the same tree. Deleting moves to the macOS Trash; nothing here is an undo step, since it
// changes files, not the project.
namespace composer::presetLibrary
{
inline const juce::String rackExtension { ".composerrack" }, trackExtension { ".composertrack" };

struct Preset
{
    juce::File file;
    juce::String name, category;
    bool instrument = false; // a rack preset for the Plugin slot
    juce::String kind;       // a track preset's kind ("track", "folder"...) and channel count
    int count = 0;
};

// Names are shown as typed. macOS keeps the Finder's "/" as ":" in a file name, so "M/S EQ" stays
// "M/S EQ" in the Finder too; only characters no file name can hold are dropped.
// shortcut: the ":" mapping is the macOS convention; Windows will need its own when it ships.
inline juce::String legal(const juce::String& name)
{
    return name.trim().replaceCharacter('/', ':').removeCharacters("\\").trimCharactersAtStart(".").substring(0, 120).trim();
}
inline juce::String shown(const juce::String& fileName) { return fileName.replaceCharacter(':', '/'); }

inline juce::Array<juce::File> folders(const juce::File& root)
{
    auto found = root.findChildFiles(juce::File::findDirectories, false);
    found.sort(); // case-insensitive
    juce::Array<juce::File> result;
    for (const auto& folder : found)
        if (!folder.getFileName().startsWithChar('.')) result.add(folder);
    return result;
}

inline juce::StringArray categories(const juce::File& root)
{
    juce::StringArray names;
    for (const auto& folder : folders(root)) names.add(shown(folder.getFileName()));
    return names;
}

// The kind is the root element's first attributes, so a listing reads only the file's head and never
// parses plugin states.
inline juce::String attributeIn(const juce::String& head, const juce::String& name)
{
    return head.fromFirstOccurrenceOf(" " + name + "=\"", false, false).upToFirstOccurrenceOf("\"", false, false);
}

inline std::vector<Preset> presets(const juce::File& root, const juce::String& category, const juce::String& extension = rackExtension)
{
    std::vector<Preset> result;
    auto files = root.getChildFile(legal(category)).findChildFiles(juce::File::findFiles, false, "*" + extension);
    files.sort();
    for (const auto& file : files)
    {
        juce::MemoryBlock block;
        if (juce::FileInputStream in(file); in.openedOk()) in.readIntoMemoryBlock(block, 512);
        const auto head = block.toString();
        const auto kind = attributeIn(head, "kind");
        result.push_back({ file, shown(file.getFileNameWithoutExtension()), category, kind == "instrument", kind, attributeIn(head, "count").getIntValue() });
    }
    return result;
}

inline juce::File fileFor(const juce::File& root, const juce::String& category, const juce::String& name, const juce::String& extension = rackExtension)
{
    return root.getChildFile(legal(category)).getChildFile(legal(name) + extension);
}

// "Name 2", "Name 3"... the first name free in the category.
inline juce::String freeName(const juce::File& root, const juce::String& category, const juce::String& name, const juce::String& extension = rackExtension)
{
    if (!fileFor(root, category, name, extension).exists()) return name.trim();
    for (int n = 2;; ++n)
        if (const auto candidate = name.trim() + " " + juce::String(n); !fileFor(root, category, candidate, extension).exists()) return candidate;
}

inline juce::Result save(const juce::File& root, const juce::String& category, const juce::String& name, const juce::ValueTree& preset,
                         const juce::String& extension = rackExtension)
{
    if (legal(name).isEmpty()) return juce::Result::fail("A preset needs a name.");
    if (legal(category).isEmpty()) return juce::Result::fail("Choose a category.");
    if (!preset.isValid()) return juce::Result::fail("What was being saved no longer exists.");
    const auto file = fileFor(root, category, name, extension);
    if (const auto made = file.getParentDirectory().createDirectory(); made.failed()) return made;
    auto xml = preset.createXml();
    if (xml == nullptr || !xml->writeTo(file)) return juce::Result::fail("The preset could not be written to " + file.getFullPathName() + ".");
    return juce::Result::ok();
}

inline juce::ValueTree load(const juce::File& file)
{
    std::unique_ptr<juce::XmlElement> xml;
    return documentXml::read(file, xml, documentXml::maximumPresetBytes).wasOk() ? juce::ValueTree::fromXml(*xml) : juce::ValueTree();
}

inline juce::Result newCategory(const juce::File& root, const juce::String& name)
{
    if (legal(name).isEmpty()) return juce::Result::fail("A category needs a name.");
    const auto folder = root.getChildFile(legal(name));
    if (folder.exists()) return juce::Result::fail("A category named " + name.trim() + " already exists.");
    return folder.createDirectory();
}

inline juce::Result renameCategory(const juce::File& root, const juce::String& from, const juce::String& to)
{
    const auto folder = root.getChildFile(legal(from)), target = root.getChildFile(legal(to));
    if (legal(to).isEmpty()) return juce::Result::fail("A category needs a name.");
    if (folder == target) return juce::Result::ok();
    if (target.exists()) return juce::Result::fail("A category named " + to.trim() + " already exists.");
    return folder.moveFileTo(target) ? juce::Result::ok() : juce::Result::fail("The category could not be renamed.");
}

inline juce::Result trash(const juce::File& file)
{
    return file.moveToTrash() ? juce::Result::ok() : juce::Result::fail("Could not move " + file.getFileName() + " to the Trash.");
}

// A move or rename never overwrites: an existing name asks the caller first.
inline juce::Result movePreset(const juce::File& file, const juce::File& root, const juce::String& category, const juce::String& name)
{
    if (legal(name).isEmpty()) return juce::Result::fail("A preset needs a name.");
    const auto target = fileFor(root, category, name, file.getFileExtension());
    if (target == file) return juce::Result::ok();
    if (target.exists()) return juce::Result::fail(name.trim() + " already exists in " + category + ".");
    return file.moveFileTo(target) ? juce::Result::ok() : juce::Result::fail("The preset could not be moved.");
}
}
