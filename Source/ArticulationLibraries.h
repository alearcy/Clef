#pragma once
// D127 — the folder of articulation libraries: list, import, new, duplicate, delete and atomic save.
// Pure file handling over D126's ArticulationMap.h; the Settings page and its commands sit on top.
#include "ArticulationMap.h"

namespace composer::articulationmap
{
// A library file's name from its library name: letters, digits, space, dash and underscore only.
inline juce::String fileStem(const juce::String& libraryName)
{
    auto stem = libraryName.retainCharacters("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 -_").trim();
    return stem.isEmpty() ? juce::String("Library") : stem;
}

// A map with the six articulations on consecutive keyswitches from C0 and nothing measured.
inline Map newTemplate(const juce::String& libraryName)
{
    Map map;
    map.library = libraryName;
    map.gain.present = true;
    map.gain.offsetsDb[0] = 0.0;
    for (int i = 0; i < articulationCount; ++i)
    {
        ArticulationDef def;
        def.articulation = static_cast<Articulation>(i);
        def.trigger.type = Trigger::Type::keyswitch;
        def.trigger.note = 24 + i;
        map.articulations[static_cast<size_t>(i)] = def;
    }
    map.articulations[static_cast<size_t>(Articulation::legato)]->velocityIsLegatoSpeed = true;
    return map;
}

class LibraryStore
{
public:
    explicit LibraryStore(juce::File libraryFolder = userFolder()) : folder(std::move(libraryFolder)) { refresh(); }

    const juce::File& directory() const { return folder; }
    const std::vector<ScanEntry>& entries() const { return list; }

    void refresh()
    {
        list = scan(folder);
        seen = fingerprint();
    }

    // True when files were added, removed or modified since the last refresh (outside the app, or by a failed edit).
    bool changedOnDisk() const { return fingerprint() != seen; }

    struct Outcome
    {
        bool ok = false;
        juce::File file;              // the library file written or removed
        juce::StringArray errors;     // why it failed
        juce::StringArray warnings;   // unknown fields found while importing
    };

    // Validates `source` and copies it into the folder under a name that is not taken. Nothing is written on failure.
    Outcome importFile(const juce::File& source)
    {
        Outcome outcome;
        const auto loaded = load(source);
        if (!loaded.ok())
        {
            outcome.errors = loaded.errors;
            return outcome;
        }
        outcome.warnings = loaded.warnings;
        return writeNew(*loaded.map, fileStem(loaded.map->library), outcome);
    }

    Outcome createNew(const juce::String& libraryName)
    {
        const auto name = uniqueLibraryName(libraryName);
        return writeNew(newTemplate(name), fileStem(name), {});
    }

    Outcome duplicate(const juce::File& file)
    {
        Outcome outcome;
        const auto loaded = load(file);
        if (!loaded.ok()) { outcome.errors = loaded.errors; return outcome; }
        auto copy = *loaded.map;
        copy.library = uniqueLibraryName(copy.library + " copy");
        return writeNew(copy, fileStem(copy.library), outcome);
    }

    // Replaces the file's content in one step: a temporary file beside it, then a rename. On any failure the
    // previous file stays untouched.
    Outcome save(const juce::File& file, const Map& map)
    {
        Outcome outcome;
        outcome.file = file;
        if (!file.getParentDirectory().isDirectory()) { outcome.errors.add("The library folder does not exist."); return outcome; }
        const auto text = serialise(map);
        if (!parse(text).ok()) { outcome.errors.add("The library is not valid and was not saved."); return outcome; }
        juce::TemporaryFile temporary(file);
        if (!temporary.getFile().replaceWithText(text) || !temporary.overwriteTargetFileWithTemporary())
        {
            outcome.errors.add("The library could not be written to " + file.getFullPathName() + ".");
            return outcome;
        }
        outcome.ok = true;
        refresh();
        return outcome;
    }

    // To the Trash; `permanently` is for tests and platforms without one.
    Outcome remove(const juce::File& file, bool permanently = false)
    {
        Outcome outcome;
        outcome.file = file;
        outcome.ok = file.existsAsFile() && (permanently ? file.deleteFile() : file.moveToTrash());
        if (!outcome.ok) outcome.errors.add("\"" + file.getFileName() + "\" could not be removed.");
        refresh();
        return outcome;
    }

    juce::String uniqueLibraryName(const juce::String& wanted) const
    {
        auto name = wanted;
        for (int n = 2; libraryNameTaken(name); ++n) name = wanted + " " + juce::String(n);
        return name;
    }

    bool libraryNameTaken(const juce::String& name) const
    {
        for (const auto& entry : list)
            if (entry.result.ok() && entry.result.map->library.equalsIgnoreCase(name)) return true;
        return false;
    }

private:
    juce::File folder;
    std::vector<ScanEntry> list;
    juce::String seen;

    juce::String fingerprint() const
    {
        juce::String text;
        for (const auto& file : folder.findChildFiles(juce::File::findFiles, false, "*.json", juce::File::FollowSymlinks::no))
            text << file.getFileName() << '|' << file.getSize() << '|' << file.getLastModificationTime().toMilliseconds() << '\n';
        return text;
    }

    juce::File freeFile(const juce::String& stem) const
    {
        auto file = folder.getChildFile(stem + ".json");
        for (int n = 2; file.exists(); ++n) file = folder.getChildFile(stem + " " + juce::String(n) + ".json");
        return file;
    }

    Outcome writeNew(const Map& map, const juce::String& stem, Outcome outcome)
    {
        if (!folder.createDirectory().wasOk()) { outcome.errors.add("The library folder could not be created."); return outcome; }
        const auto file = freeFile(stem);
        auto written = save(file, map);
        written.warnings = outcome.warnings;
        return written;
    }
};
} // namespace composer::articulationmap
