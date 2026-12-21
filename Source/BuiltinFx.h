#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

// D139-D141: Clef's own effects (equalizer, compressor, IR loader). They are Tracktion plugins with a
// stable xmlTypeName, created by the host behaviour's createCustomPlugin, and they reach the composer as
// ordinary plugins: the plugin list and pickers show them under the maker "Clef" with the format "Clef",
// and an insert slot or a rack takes them like a VST3 or an Audio Unit.
namespace composer::builtinFx
{
inline constexpr const char* formatName = "Clef";
inline constexpr const char* makerName = "Clef";
inline constexpr const char* equalizerType = "composerEqualizer";
inline constexpr const char* compressorType = "composerCompressor";
inline constexpr const char* irLoaderType = "composerIrLoader";

inline juce::StringArray types() { return { equalizerType, compressorType, irLoaderType }; }
inline bool isType(const juce::String& type) { return types().contains(type); }

inline juce::PluginDescription describe(const juce::String& type, const juce::String& name, const juce::String& category)
{
    juce::PluginDescription d;
    d.name = d.descriptiveName = name;
    d.pluginFormatName = formatName;
    d.manufacturerName = makerName;
    d.category = "Fx|" + category;
    d.fileOrIdentifier = type;
    d.uniqueId = d.deprecatedUid = type.hashCode();
    d.isInstrument = false;
    d.numInputChannels = d.numOutputChannels = 2;
    d.version = "1.0";
    return d;
}

inline juce::Array<juce::PluginDescription> descriptions()
{
    return { describe(equalizerType, "Clef EQ", "EQ"), describe(compressorType, "Clef Compressor", "Dynamics"),
             describe(irLoaderType, "Clef IR Loader", "Reverb") };
}

inline bool isBuiltin(const juce::PluginDescription& d) { return d.pluginFormatName == formatName && isType(d.fileOrIdentifier); }
inline juce::String typeOf(const juce::PluginDescription& d) { return isBuiltin(d) ? d.fileOrIdentifier : juce::String(); }
}
