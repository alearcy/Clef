#pragma once
#include <juce_core/juce_core.h>
#include <functional>

// D124: an ARA plugin reads a part's audio at the engine's sample rate. The session maps an original file to its
// copy at that rate (or to itself); the ARA host Tracktion gives the plugin (the generated copy of
// tracktion_ARAFileReader.cpp and its wrapper header, cmake/TracktionMidiSafety.cmake) asks for the file here.
namespace composer::araSource
{
// Set by the one live ProjectSession. Called from Tracktion's threads too: it must be quick and thread-safe.
inline std::function<juce::File(const juce::File&)> atEngineRate;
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
