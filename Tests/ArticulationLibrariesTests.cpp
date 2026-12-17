// D127 — the library folder: list, import (valid, invalid, warnings, never overwriting), new, duplicate,
// atomic save, delete and change detection.
#include "ArticulationLibraries.h"
#include <iostream>
#include <stdexcept>

using namespace composer::articulationmap;

namespace
{
void require(bool condition, const juce::String& message)
{
    if (!condition) throw std::runtime_error(message.toStdString());
}

juce::File fixture() { return juce::File(CLEF_FIXTURE_DIR).getChildFile("css-articulation-map.json"); }

struct TempFolder
{
    juce::File dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("clef-d127-" + juce::String(juce::Random::getSystemRandom().nextInt64()));
    TempFolder() { dir.createDirectory(); }
    ~TempFolder() { dir.deleteRecursively(); }
};

void emptyAndTemplate()
{
    TempFolder temp;
    LibraryStore store(temp.dir.getChildFile("ArticulationMaps")); // does not exist yet
    require(store.entries().empty(), "A missing folder lists nothing");
    const auto made = store.createNew("My Strings");
    require(made.ok && made.file.getFileName() == "My Strings.json", "New writes a file named after the library and creates the folder");
    require(store.entries().size() == 1 && store.entries()[0].result.ok(), "The template is a valid library");
    const auto& map = *store.entries()[0].result.map;
    int present = 0;
    for (int i = 0; i < articulationCount; ++i) present += map.find(static_cast<Articulation>(i)) != nullptr ? 1 : 0;
    require(present == 6 && map.find(Articulation::sustain)->trigger.note == 24 && map.find(Articulation::pizzicato)->trigger.note == 29, "Six articulations from C0");
    require(!map.find(Articulation::staccato)->delay.ms && map.gain.offsetsDb[0] == 0.0 && !map.gain.offsetsDb[1], "Nothing is measured");
    const auto second = store.createNew("My Strings");
    require(second.ok && second.file.getFileName() == "My Strings 2.json", "A taken name gets a numeric suffix");
    require(fileStem("A/B: C?*") == "AB C", "File names keep letters, digits, space, dash and underscore");
}

void importing()
{
    TempFolder temp;
    LibraryStore store(temp.dir);
    const auto first = store.importFile(fixture());
    require(first.ok && first.file.getFileName() == "Cinematic Studio Strings.json", "Import saves under the library name");
    const auto again = store.importFile(fixture());
    require(again.ok && again.file.getFileName() == "Cinematic Studio Strings 2.json", "Import never overwrites");
    require(store.entries().size() == 2, "Both files are listed");

    const auto bad = temp.dir.getChildFile("source-bad.json");
    bad.replaceWithText("{ \"schema_version\": 5, \"library\": \"X\" }");
    const auto before = store.entries().size();
    const auto failed = store.importFile(bad);
    require(!failed.ok && failed.errors.size() > 0 && failed.errors[0].contains("schema_version"), "An invalid file is refused with its reason");
    bad.deleteFile();
    store.refresh();
    require(store.entries().size() == before, "Nothing is copied on failure");

    const auto warn = temp.dir.getChildFile("source-warn.json");
    warn.replaceWithText(R"({ "schema_version": 1, "library": "W", "extra": 1, "articulations": { "sustain": { "trigger": { "type": "keyswitch", "note": "C0" } } } })");
    const auto warned = store.importFile(warn);
    require(warned.ok && warned.warnings.size() == 1, "Warnings are reported after import");
    require(!store.importFile(temp.dir.getChildFile("missing.json")).ok, "A missing source fails");
}

void duplicateAndSave()
{
    TempFolder temp;
    LibraryStore store(temp.dir);
    const auto imported = store.importFile(fixture());
    const auto copy = store.duplicate(imported.file);
    require(copy.ok && copy.file.getFileName() == "Cinematic Studio Strings copy.json", "Duplicate adds ' copy'");
    require(store.entries().size() == 2 && store.libraryNameTaken("cinematic studio strings copy"), "The copy has its own library name");
    require(store.duplicate(imported.file).file.getFileName() == "Cinematic Studio Strings copy 2.json", "A second copy is numbered");

    auto map = *load(imported.file).map;
    map.articulations[static_cast<size_t>(Articulation::staccato)]->delay.ms = -75.0;
    map.gain.offsetsDb[static_cast<size_t>(Articulation::marcato)] = -2.5;
    map.articulations[static_cast<size_t>(Articulation::legato)]->delay.zones[2].ms = std::nullopt;
    require(store.save(imported.file, map).ok, "Save writes the edited map");
    const auto reread = *load(imported.file).map;
    require(reread == map, "The saved file reads back equal, nulls included");
    require(reread.find(Articulation::staccato)->delay.ms == -75.0, "The edit is in the file");

    const auto textBefore = imported.file.loadFileAsString();
    const auto fail = store.save(temp.dir.getChildFile("no-such-folder").getChildFile("x.json"), map);
    require(!fail.ok && !fail.errors.isEmpty(), "A failed save reports an error");
    require(imported.file.loadFileAsString() == textBefore, "A failed save leaves other files untouched");

    auto broken = map;
    broken.articulations[static_cast<size_t>(Articulation::legato)]->delay.zones[1].lowVelocity = 10; // overlaps zone 0: not a valid map
    const auto refused = store.save(imported.file, broken);
    require(!refused.ok && imported.file.loadFileAsString() == textBefore, "An invalid map is never written; the old file stays");
}

void removeAndChanges()
{
    TempFolder temp;
    LibraryStore store(temp.dir);
    const auto a = store.createNew("A");
    store.createNew("B");
    require(!store.changedOnDisk(), "No change right after a refresh");
    temp.dir.getChildFile("C.json").replaceWithText(R"({ "schema_version": 1, "library": "C", "articulations": { "sustain": { "trigger": { "type": "keyswitch", "note": "C0" } } } })");
    require(store.changedOnDisk(), "A file added from outside is noticed");
    store.refresh();
    require(store.entries().size() == 3 && !store.changedOnDisk(), "Refresh picks it up");
    juce::Thread::sleep(20);
    auto text = a.file.loadFileAsString();
    a.file.replaceWithText(text + " ");
    require(store.changedOnDisk(), "A file changed from outside is noticed");
    store.refresh();
    require(store.remove(a.file, true).ok && store.entries().size() == 2, "Delete removes the file and relists");
    require(!store.remove(a.file, true).ok, "Deleting a missing file reports an error");
    require(!store.changedOnDisk(), "Our own changes are not 'external'");
}
} // namespace

int main()
{
    try
    {
        emptyAndTemplate();
        importing();
        duplicateAndSave();
        removeAndChanges();
        std::cout << "Articulation library tests passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
