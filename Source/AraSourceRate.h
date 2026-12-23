#pragma once
#include <juce_core/juce_core.h>
#include <functional>
#include <map>

// D124: an ARA plugin reads a part's audio at the engine's sample rate. The session maps an original file to its
// copy at that rate (or to itself); the ARA host Tracktion gives the plugin (the generated copy of
// tracktion_ARAFileReader.cpp and its wrapper header, cmake/TracktionMidiSafety.cmake) asks for the file here.
namespace composer::araSource
{
// Set by the one live ProjectSession. Called from Tracktion's threads too: it must be quick and thread-safe.
inline std::function<juce::File(const juce::File&)> atEngineRate;
// An untitled project's media folder -> the package its first save moved it into. A plugin keeps the source it was given
// before the save, and may ask for a new reader of it at any time. Message thread only, like the readers' creation.
inline std::map<juce::String, juce::File> movedFolders;
// On a part: the rate of the file its plugin was given, 0 for the original itself. A plugin throws edits away when their
// source comes back at another rate, so a part goes on reading the file its edits were made on, whatever the device.
inline const juce::Identifier rateId { "composerAraSourceRate" };
inline juce::String copyName(const juce::File& original, int rate) { return original.getFileNameWithoutExtension() + " " + juce::String(rate) + " Hz.wav"; }
}

// The file the part's edits were made on, or none: a part new to its plugin, or a copy that is no longer there. RePitch
// crashes on a source at another rate than the engine's (D124), so its parts always follow the engine.
template <typename Clip>
juce::File composerAraEditedFile(Clip& clip)
{
    const auto file = clip.getAudioFile();
    const auto original = file.getFile();
    if (clip.araPluginDescription.get().name.containsIgnoreCase("RePitch")) return {};
    if (clip.state.hasProperty(composer::araSource::rateId))
    {
        const int rate = clip.state[composer::araSource::rateId];
        const auto edited = rate > 0 ? original.getSiblingFile(composer::araSource::copyName(original, rate)) : original;
        return edited.existsAsFile() ? edited : juce::File();
    }
    // Saved before the rate was kept: the ID names the file by its path. In a project that moved since it names neither,
    // and the edits are taken as made on the original, as all were before the copies existed.
    const auto saved = clip.state["araSourceID"].toString();
    if (saved.isEmpty()) return {};
    for (const auto& copy : original.getParentDirectory().findChildFiles(juce::File::findFiles, false, original.getFileNameWithoutExtension() + " * Hz.wav"))
        if (decltype(clip.getAudioFile())(*file.engine, copy).getHashString() == saved) return copy;
    return original.existsAsFile() ? original : juce::File();
}

template <typename Clip>
auto composerAraAudioFile(Clip& clip)
{
    auto file = clip.getAudioFile();
    if (const auto edited = composerAraEditedFile(clip); edited != juce::File())
        return edited == file.getFile() ? file : decltype(file)(*file.engine, edited);
    if (composer::araSource::atEngineRate)
        if (const auto mapped = composer::araSource::atEngineRate(file.getFile()); mapped != file.getFile() && mapped.existsAsFile())
            return decltype(file)(*file.engine, mapped);
    return file;
}

// The plugin has just been given `file` for the part.
template <typename Clip, typename AudioFileType>
void composerAraRememberSource(Clip& clip, const AudioFileType& file)
{
    const bool original = file.getFile() == clip.getAudioFile().getFile();
    clip.state.setProperty(composer::araSource::rateId, original ? 0 : juce::roundToInt(file.getInfo().sampleRate), nullptr);
}

template <typename AudioFileType>
AudioFileType composerAraReadableFile(const AudioFileType& file)
{
    const auto audio = file.getFile().getParentDirectory();
    const auto moved = composer::araSource::movedFolders.find(audio.getParentDirectory().getFullPathName());
    if (moved == composer::araSource::movedFolders.end() || file.getFile().existsAsFile()) return file;
    return AudioFileType(*file.engine, moved->second.getChildFile(audio.getFileName()).getChildFile(file.getFile().getFileName()));
}
