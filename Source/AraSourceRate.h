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
}

template <typename Clip>
auto composerAraAudioFile(Clip& clip)
{
    auto file = clip.getAudioFile();
    if (composer::araSource::atEngineRate)
        if (const auto mapped = composer::araSource::atEngineRate(file.getFile()); mapped != file.getFile() && mapped.existsAsFile())
            return decltype(file)(*file.engine, mapped);
    return file;
}

template <typename AudioFileType>
AudioFileType composerAraReadableFile(const AudioFileType& file)
{
    const auto audio = file.getFile().getParentDirectory();
    const auto moved = composer::araSource::movedFolders.find(audio.getParentDirectory().getFullPathName());
    if (moved == composer::araSource::movedFolders.end() || file.getFile().existsAsFile()) return file;
    return AudioFileType(*file.engine, moved->second.getChildFile(audio.getFileName()).getChildFile(file.getFile().getFileName()));
}
