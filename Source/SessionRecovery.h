#pragma once
#include "DocumentXml.h"
#include "ProjectPackage.h"
#include <algorithm>
#include <map>
#include <vector>
#if JUCE_MAC
 #include <sys/clonefile.h>
 #include <sys/stat.h>
 #include <unistd.h>
#endif

namespace composer::recovery
{
struct Entry
{
    juce::File checkpoint, original;
    juce::Time time;
    juce::String name() const { return original == juce::File() ? "Untitled session" : original.getFileNameWithoutExtension(); }
};

inline bool writeXml(const juce::XmlElement& xml, const juce::File& target)
{
    juce::TemporaryFile temporary(target);
    return xml.writeTo(temporary.getFile()) && temporary.overwriteTargetFileWithTemporary();
}

inline juce::File originalFile(const juce::File& checkpoint)
{
    if (const auto info = juce::XmlDocument::parse(checkpoint.getChildFile("Recovery.xml")))
    {
        const auto path = info->getStringAttribute("original");
        if (juce::File::isAbsolutePath(path)) return juce::File(path);
    }
    return {};
}

inline std::vector<Entry> checkpoints(const juce::File& slot)
{
    std::vector<Entry> entries;
    for (const auto& item : juce::RangedDirectoryIterator(slot, false, projectPackage::openWildcard, juce::File::findDirectories))
    {
        const auto file = item.getFile();
        const auto xml = projectPackage::editFile(file);
        if (!file.isSymbolicLink() && file.getFileName().startsWith("Checkpoint-") && xml.existsAsFile()
            && file.getChildFile("Recovery.xml").existsAsFile())
            entries.push_back({ file, originalFile(file), xml.getLastModificationTime() });
    }
    std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b)
    { return a.checkpoint.getFileName() > b.checkpoint.getFileName(); });
    return entries;
}

inline std::vector<Entry> available(const juce::File& root)
{
    std::vector<Entry> entries;
    for (const auto& item : juce::RangedDirectoryIterator(root, false, "Session-*", juce::File::findDirectories))
        for (const auto& entry : item.getFile().isSymbolicLink() ? std::vector<Entry>() : checkpoints(item.getFile()))
        {
            std::unique_ptr<juce::XmlElement> xml;
            if (documentXml::read(projectPackage::editFile(entry.checkpoint), xml, documentXml::maximumProjectBytes).wasOk()
                && xml && xml->hasTagName("EDIT"))
            {
                entries.push_back(entry);
                break;
            }
        }
    std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) { return a.time > b.time; });
    return entries;
}

inline bool retire(const juce::File& slot)
{
    const auto retired = slot.getSiblingFile("Retired-" + juce::Uuid().toString());
    if (!slot.moveFileTo(retired)) return false;
    retired.deleteRecursively();
    return true;
}

inline void clearInterruptedWork(const juce::File& root)
{
    // Single-instance app, called before opening a session. A capture without a local hard link
    // can still refer to its previous working directory. Keep that directory until the copy retires.
    std::vector<juce::File> captureSources;
    for (const auto& slot : root.findChildFiles(juce::File::findDirectories, false, "Session-*"))
    {
        if (slot.isSymbolicLink()) continue;
        for (const auto& stage : slot.findChildFiles(juce::File::findDirectories, false, "Writing-*"))
            if (!stage.isSymbolicLink()) stage.deleteRecursively();
        for (const auto& entry : checkpoints(slot))
            for (const auto& manifest : entry.checkpoint.findChildFiles(juce::File::findFiles, false, "Capture-*.xml"))
                if (const auto input = juce::XmlDocument::parse(manifest))
                {
                    const auto source = input->getStringAttribute("source");
                    if (juce::File::isAbsolutePath(source)) captureSources.emplace_back(source);
                }
    }
    for (const auto& work : root.findChildFiles(juce::File::findDirectories, false, "Work-*"))
        if (!work.isSymbolicLink() && std::none_of(captureSources.begin(), captureSources.end(),
            [&](const auto& source) { return source.isAChildOf(work); }))
            work.deleteRecursively();
    for (const auto& retired : root.findChildFiles(juce::File::findDirectories, false, "Retired-*"))
        if (!retired.isSymbolicLink()) retired.deleteRecursively();
}

inline bool copyMedia(const juce::File& source, const juce::File& target)
{
#if JUCE_MAC
    if (::clonefile(source.getFullPathName().toRawUTF8(), target.getFullPathName().toRawUTF8(), 0) == 0)
        return true;
#endif
    return source.copyFileTo(target);
}

inline bool carryMedia(const juce::File& source, const juce::File& target, const juce::File& previous = {})
{
    if (source == juce::File()) return true;
    auto old = previous == juce::File() ? nullptr : juce::XmlDocument::parse(previous.getChildFile("Media.xml"));
    std::map<juce::String, juce::String> previousStamps;
    if (old)
        for (auto* entry : old->getChildIterator())
            previousStamps.emplace(entry->getStringAttribute("path"), entry->getStringAttribute("stamp"));
    juce::XmlElement manifest("MEDIA");
    for (const auto* folder : { projectPackage::audioFolder, projectPackage::frozenFolder })
    {
        const auto from = source.getChildFile(folder), to = target.getChildFile(folder);
        if (!from.isDirectory()) continue;
        if (to.createDirectory().failed()) return false;
        for (const auto& item : juce::RangedDirectoryIterator(from, false, "*", juce::File::findFiles))
        {
            const auto file = item.getFile(), destination = to.getChildFile(file.getFileName());
            if (file.isSymbolicLink()) continue;
            const auto relative = file.getRelativePathFrom(source);
            bool reused = false;
#if JUCE_MAC
            struct stat stamp {};
            if (::stat(file.getFullPathName().toRawUTF8(), &stamp) != 0) return false;
            const auto signature = juce::String::formatted("%llu:%llu:%lld:%lld:%ld:%lld:%ld",
                (unsigned long long) stamp.st_dev, (unsigned long long) stamp.st_ino, (long long) stamp.st_size,
                (long long) stamp.st_mtimespec.tv_sec, stamp.st_mtimespec.tv_nsec,
                (long long) stamp.st_ctimespec.tv_sec, stamp.st_ctimespec.tv_nsec);
            if (const auto match = previousStamps.find(relative); match != previousStamps.end() && match->second == signature)
                reused = ::link(previous.getChildFile(relative).getFullPathName().toRawUTF8(),
                                destination.getFullPathName().toRawUTF8()) == 0;
            auto* entry = manifest.createNewChildElement("FILE");
            entry->setAttribute("path", relative);
            entry->setAttribute("stamp", signature);
#endif
            if (!reused && !copyMedia(file, destination)) return false;
        }
    }
    return manifest.writeTo(target.getChildFile("Media.xml"));
}

inline bool stageOpen(const juce::File& checkpoint, const juce::File& work)
{
    return work.createDirectory().wasOk()
        && carryMedia(checkpoint, work)
        && projectPackage::editFile(checkpoint).copyFileTo(projectPackage::editFile(work));
}
}
