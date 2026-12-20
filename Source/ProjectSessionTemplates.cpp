#include "ProjectSession.h"
#include "ProjectTemplates.h"
#include "PresetLibrary.h"

namespace te = tracktion;

namespace composer
{
namespace
{
const juce::Identifier chordListTag { "COMPOSERCHORDS" }, takesTag { "COMPOSER_TAKES" };
constexpr auto defaultKey = "defaultTemplate";

// What a template without parts drops: the parts, their takes, the chords and the points of every
// automation curve (the curves stay, so the lanes stay).
void stripParts(juce::ValueTree state)
{
    state.removeChild(state.getChildWithName(chordListTag), nullptr);
    state.removeProperty("composerSelectedPart", nullptr);
    state.removeProperty("composerSelectedParts", nullptr);
    std::function<void(juce::ValueTree, bool)> walk = [&](juce::ValueTree tree, bool channel)
    {
        for (int i = tree.getNumChildren(); --i >= 0;)
        {
            const auto child = tree.getChild(i);
            if ((channel && te::Clip::isClipState(child)) || child.hasType(takesTag)) { tree.removeChild(i, nullptr); continue; }
            if (child.hasType(te::IDs::POINT)) { tree.removeChild(i, nullptr); continue; }
            walk(child, channel);
        }
    };
    // Only the channels hold parts: the marker track's clips are the markers, which stay.
    for (auto track : state)
        if (track.hasType(te::IDs::TRACK)) walk(track, true);
        else if (!track.hasType(te::IDs::MARKERTRACK)) walk(track, false);
}

// Every "Audio/..." and "Frozen/..." the tree names.
void collectMedia(const juce::ValueTree& tree, juce::StringArray& found)
{
    for (int i = 0; i < tree.getNumProperties(); ++i)
        if (const auto value = tree.getProperty(tree.getPropertyName(i)).toString();
            value.startsWith(juce::String(projectPackage::audioFolder) + "/") || value.startsWith(juce::String(projectPackage::frozenFolder) + "/"))
            found.addIfNotAlreadyThere(value);
    for (const auto& child : tree) collectMedia(child, found);
}
}

juce::File ProjectSession::templateLibraryRoot() const
{
    return templateLibrary != juce::File() ? templateLibrary
                                           : juce::File::getSpecialLocation(juce::File::userMusicDirectory).getChildFile("Composer DAW").getChildFile("Templates");
}

void ProjectSession::setTemplateLibraryRoot(const juce::File& root) { templateLibrary = root; }

bool ProjectSession::isTemplateDocument() const { return projectTemplate::isTemplate(documentFile); }

bool ProjectSession::documentHasParts() const
{
    if (edit == nullptr) return false;
    for (auto* track : channelTracks(*edit))
        if (!track->getClips().isEmpty()) return true;
    return false;
}

juce::Result ProjectSession::saveAsTemplate(const juce::String& category, const juce::String& name, bool includeParts,
                                            TemplateClash onClash, juce::File* written)
{
    if (edit == nullptr) return juce::Result::fail("There is no document to save.");
    if (audioImportJob) return juce::Result::fail("Wait for the audio import to finish, or cancel it, before saving a template.");
    if (presetLibrary::legal(name).isEmpty()) return juce::Result::fail("A template needs a name.");
    if (presetLibrary::legal(category).isEmpty()) return juce::Result::fail("Choose a category.");
    const auto root = templateLibraryRoot();
    auto finalName = name.trim();
    auto target = projectTemplate::fileFor(root, category, finalName);
    const bool exists = target.exists();
    if (exists && onClash == TemplateClash::fail) return juce::Result::fail(finalName + " already exists in " + category + ".");
    if (exists && onClash == TemplateClash::keepBoth)
    {
        finalName = projectTemplate::freeName(root, category, finalName);
        target = projectTemplate::fileFor(root, category, finalName);
    }
    flushForSave();
    flushStateSelectively();
    auto state = edit->state.createCopy();
    if (!includeParts) stripParts(state);
    if (const auto made = target.getParentDirectory().createDirectory(); made.failed()) return made;
    const auto tag = juce::String::toHexString(juce::Random::getSystemRandom().nextInt64());
    const auto building = target.getSiblingFile(target.getFileName() + ".writing-" + tag);
    const auto fail = [&](const juce::String& reason) { building.deleteRecursively(); return juce::Result::fail(reason); };
    if (!building.createDirectory() || !building.getChildFile(projectPackage::audioFolder).createDirectory())
        return fail("The template could not be written to " + target.getFullPathName() + ".");
    if (includeParts)
    {
        juce::StringArray media;
        collectMedia(state, media);
        for (const auto& reference : media)
        {
            const auto source = projectPackage::resolve(mediaRoot(), reference);
            if (!source.existsAsFile()) continue; // a missing file stays missing, as in the document
            const auto copy = building.getChildFile(reference);
            if (!copy.getParentDirectory().createDirectory().wasOk() || !source.copyFileTo(copy))
                return fail("Could not copy " + source.getFileName() + " into the template.");
        }
    }
    const auto xml = state.createXml();
    if (xml == nullptr || !xml->writeTo(projectPackage::editFile(building))) return fail("The template document could not be written.");
    if (const auto info = projectTemplate::writeInfo(building, includeParts); info.failed()) return fail(info.getErrorMessage());
    // Overwrite sets the old package aside until the new one is in place, then moves it to the Trash.
    juce::File aside;
    if (target.exists())
    {
        aside = target.getSiblingFile(target.getFileName() + ".replacing-" + tag);
        if (!target.moveFileTo(aside)) return fail("The existing template could not be replaced.");
    }
    if (!building.moveFileTo(target))
    {
        if (aside != juce::File()) aside.moveFileTo(target);
        return fail("The template could not be written to " + target.getFullPathName() + ".");
    }
    if (aside != juce::File() && !aside.moveToTrash()) aside.deleteRecursively();
    if (written != nullptr) *written = target;
    return juce::Result::ok();
}

juce::Result ProjectSession::stageTemplate(const juce::File& package, juce::File& work) const
{
    if (!projectTemplate::isTemplate(package) || !projectPackage::exists(package))
        return juce::Result::fail("That template is no longer in the library.");
    work = recoveryDirectory().getChildFile("Work-" + juce::Uuid().toString());
    if (!package.copyDirectoryTo(work))
    {
        work.deleteRecursively();
        return juce::Result::fail("Could not prepare a copy of the template.");
    }
    return juce::Result::ok();
}

juce::Result ProjectSession::newFromTemplate(const juce::File& package)
{
    juce::File work;
    if (const auto staged = stageTemplate(package, work); staged.failed()) return staged;
    const auto result = open(work, true);
    if (result.failed()) work.deleteRecursively();
    return result;
}

juce::File ProjectSession::defaultTemplate(bool* missing) const
{
    if (missing != nullptr) *missing = false;
    const auto stored = engine->getPropertyStorage().getPropertiesFile().getValue(defaultKey);
    if (stored.isEmpty()) return {};
    const auto found = projectTemplate::find(templateLibraryRoot(), stored.upToFirstOccurrenceOf("\t", false, false),
                                             stored.fromFirstOccurrenceOf("\t", false, false));
    if (found == juce::File() && missing != nullptr) *missing = true;
    return found;
}

juce::Result ProjectSession::setDefaultTemplate(const juce::File& package)
{
    auto& properties = engine->getPropertyStorage().getPropertiesFile();
    if (package == juce::File()) properties.removeValue(defaultKey);
    else
    {
        if (!projectPackage::exists(package)) return juce::Result::fail("That template is no longer in the library.");
        const auto [category, name] = projectTemplate::identify(package);
        properties.setValue(defaultKey, category + "\t" + name);
    }
    return properties.saveIfNeeded() ? juce::Result::ok() : juce::Result::fail("The default template could not be saved.");
}
}
