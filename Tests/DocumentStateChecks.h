#pragma once
// D142: leftover ARA edits are not written, repeated large values are written once, and every owner has its value back.
// Included by ProjectSessionTests.cpp, after StartupStorageChecks.
#include "DocumentState.h"

namespace composer
{
inline void checkDocumentState(const juce::File& directory)
{
    const auto text = [](const juce::String& start, int size) { return start + juce::String::repeatedString("s", size - start.length()); };
    const int large = static_cast<int>(documentState::sharedBytes);
    const auto edits = text("edits", large), response = text("response", large + 100), sameSize = text("other", large), small = text("small", large - 1);

    ProjectSession session(directory.getChildFile("StateSettings"));
    session.setTemplateLibraryRoot(directory.getChildFile("StateTemplates")); // never the composer's own library
    const auto editState = [] { return tracktion::Engine::getEngines().getLast()->getActiveEdits().getEdits()[0]->state; };
    // Values on nodes of our own: what is written and read does not depend on the plugins installed.
    const auto fill = [&](juce::ValueTree root)
    {
        juce::ValueTree holder("COMPOSERSTATETEST");
        const auto add = [&](const char* type, const char* name, std::initializer_list<std::pair<const char*, juce::String>> values)
        {
            juce::ValueTree node(type);
            node.setProperty("name", name, nullptr);
            for (const auto& [key, value] : values) node.setProperty(key, value, nullptr);
            holder.appendChild(node, nullptr);
        };
        add("AUDIOCLIP", "rendered", { { "araPluginDescription", "plugin" }, { "araArchive", edits }, { "araArchiveSourceID", "1" } });
        add("AUDIOCLIP", "rendered copy", { { "araPluginDescription", "plugin" }, { "araArchive", edits }, { "araArchiveSourceID", "1" }, { "irData", response } });
        add("AUDIOCLIP", "left ARA", { { "araArchive", edits }, { "araArchiveSourceID", "1" }, { "araArchiveModID", "2" }, { "araDocumentArchiveID", "3" } });
        add("PLUGIN", "impulse response", { { "irData", response } });
        add("PLUGIN", "same size", { { "irData", sameSize } });
        add("PLUGIN", "small", { { "irData", small } });
        add("PLUGIN", "small copy", { { "irData", small } });
        root.removeChild(root.getChildWithName(holder.getType()), nullptr);
        root.appendChild(holder, nullptr);
    };
    const auto intact = [&](const juce::ValueTree& root)
    {
        const auto holder = root.getChildWithName("COMPOSERSTATETEST");
        const auto value = [&](int node, const char* name) { return holder.getChild(node)[name].toString(); };
        const auto left = holder.getChild(2);
        return holder.getNumChildren() == 7 && value(0, "araArchive") == edits && value(1, "araArchive") == edits && value(1, "araArchiveSourceID") == "1"
            && value(1, "irData") == response && value(3, "irData") == response && value(4, "irData") == sameSize && value(5, "irData") == small
            && value(6, "irData") == small && left["name"].toString() == "left ARA" && left.getNumProperties() == 1
            && !root.getChildWithName(documentState::sharedTag).isValid() && !holder.getChild(1).hasProperty(documentState::usesAttribute)
            && static_cast<int>(root["composerSchemaVersion"]) == documentState::currentSchema;
    };
    const auto occurrences = [](const juce::String& document, const juce::String& value)
    {
        int count = 0;
        for (int at = document.indexOf(value); at >= 0; at = document.indexOf(at + value.length(), value)) ++count;
        return count;
    };

    const auto plain = directory.getChildFile("StatePlain.clefproject");
    require(session.save(plain).wasOk() && projectPackage::editFile(plain).loadFileAsString().contains("composerSchemaVersion=\"3\""),
            "D142: a document without repeated state stays readable by older versions");

    // A plugin's ARA document goes once no part names the plugin; it stays when a part does not say clearly which it is in.
    {
        const auto description = [](const juce::String& name) { return "<PLUGIN name=\"" + name + "\" format=\"VST3\" uniqueId=\"1\"/>"; };
        const auto kept = [&](std::initializer_list<std::pair<const char*, juce::String>> parts)
        {
            juce::XmlElement root("EDIT");
            auto* holder = root.createNewChildElement("ARADOCUMENT");
            for (const auto* id : { "VST3-Used-aa-1", "VST3-Used Too-bb-2", "VST3-Gone-cc-3" })
            {
                auto* stored = holder->createNewChildElement("ARAPLUGIN");
                stored->setAttribute("id", id);
                stored->setAttribute("data", "edits");
            }
            for (const auto& [mode, plugin] : parts)
            {
                auto* part = root.createNewChildElement("TRACK")->createNewChildElement("AUDIOCLIP");
                part->setAttribute("elastiqueMode", mode);
                if (plugin.isNotEmpty()) part->setAttribute("araPluginDescription", plugin);
            }
            documentState::compact(root);
            juce::StringArray ids;
            for (const auto* stored : holder->getChildIterator()) ids.add(stored->getStringAttribute("id"));
            return ids.joinIntoString(",");
        };
        const juce::String all("VST3-Used-aa-1,VST3-Used Too-bb-2,VST3-Gone-cc-3");
        require(kept({ { "5", description("Used") }, { "15", description("Used Too") }, { "15", {} } }) == "VST3-Used-aa-1,VST3-Used Too-bb-2",
                "D142: the documents of a live and a sleeping part's plugins stay, the unused one goes");
        require(kept({ { "5", description("Used") } }) == "VST3-Used-aa-1", "D142: a plugin is matched by its whole name");
        require(kept({ { "15", {} } }).isEmpty(), "D142: without parts in ARA no document stays");
        require(kept({ { "5", description("Used") }, { "5", {} } }) == all, "D142: a part in ARA without a plugin keeps every document");
        require(kept({ { "5", description("Used") }, { "15", "unreadable" } }) == all, "D142: an unreadable plugin keeps every document");
    }

    fill(editState());
    const auto document = directory.getChildFile("State.clefproject");
    require(session.save(document).wasOk(), "D142: save");
    const auto written = projectPackage::editFile(document).loadFileAsString();
    require(occurrences(written, edits) == 1 && occurrences(written, response) == 1 && occurrences(written, sameSize) == 1 && occurrences(written, small) == 2
            && written.contains("composerSchemaVersion=\"4\""), "D142: repeated large values are written once, in a document older versions refuse");
    require(editState().getChildWithName("COMPOSERSTATETEST").getChild(2)["araArchive"].toString() == edits
            && static_cast<int>(editState()["composerSchemaVersion"]) == documentState::currentSchema, "D142: the open session keeps a left part's edits for undo");
    require(StartupStorageChecks::checkpoint(session).wasOk(), "D142: a recovery copy");
    const auto copies = recovery::available(session.recoveryDirectory());
    require(copies.size() == 1 && projectPackage::editFile(copies[0].checkpoint).getSize() < written.length() + large, "D142: the recovery copy is compact too");
    juce::File asTemplate;
    require(session.saveAsTemplate("State", "Compact", true, ProjectSession::TemplateClash::overwrite, &asTemplate).wasOk(), "D142: a template");
    require(occurrences(projectPackage::editFile(asTemplate).loadFileAsString(), response) == 1, "D142: the template is compact too");

    for (const auto& file : { document, copies[0].checkpoint, asTemplate })
    {
        ProjectSession reopened(directory.getChildFile("StateReopened"));
        const auto result = reopened.open(file);
        require(result.wasOk() && intact(editState()), ("D142: every owner has its value back: " + file.getFileName() + " " + result.getErrorMessage()).toRawUTF8());
    }

    // Damaged documents are refused, the open one stays.
    require(session.open(document).wasOk() && intact(editState()), "D142: reopen in place");
    const auto damaged = directory.getChildFile("StateDamaged.clefproject");
    require(damaged.createDirectory().wasOk(), "D142: a damaged package");
    const auto withUse = [&](const juce::String& use) { return written.replaceFirstOccurrenceOf("araArchive=0", use); };
    require(written.contains("composerShared=\"araArchive=0"), "D142: the first use names its value");
    for (const auto& broken : { withUse("araArchive=7"), withUse("araArchive=-1"), withUse("araArchive="), withUse("araArchive"), withUse("&lt;=0"),
                                withUse("araArchive=99999999999999999999"), written.replace("SHARED>", "GONE>").replace("<SHARED", "<GONE") })
    {
        require(projectPackage::editFile(damaged).replaceWithText(broken), "D142: write a damaged document");
        const auto result = session.open(damaged);
        require(result.failed() && result.getErrorMessage().contains("damaged") && session.file() == document && intact(editState()),
                ("D142: a damaged document is refused and the open one stays: " + result.getErrorMessage()).toRawUTF8());
    }
}
}
