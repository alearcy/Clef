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

// Value texts: whole numbers (Arcy, 2026-12-21). Only where a whole number would hide the setting does
// a value keep one decimal: a Q or ratio below 10 and a time below 1 ms.
namespace text
{
inline juce::String whole(float v) { return juce::String(juce::roundToInt(v)); }
inline juce::String db(float v) { return whole(v) + " dB"; }
inline juce::String hz(float v) { return whole(v) + " Hz"; }
inline juce::String ms(float v) { return (v < 1.0f ? juce::String(v, 1) : whole(v)) + " ms"; }
inline juce::String percent(float v) { return whole(v * 100.0f) + " %"; }
inline juce::String fine(float v) { return v < 10.0f ? juce::String(v, 1) : whole(v); }
// Seconds as milliseconds below 10 s, so a length still reads in whole numbers.
inline juce::String seconds(float v) { return v < 10.0f ? whole(v * 1000.0f) + " ms" : whole(v) + " s"; }
// Reads a typed value back: "2.5k" and "2.5 kHz" are 2500.
inline float number(const juce::String& s)
{
    return s.retainCharacters("-0123456789.").getFloatValue() * (s.containsIgnoreCase("k") ? 1000.0f : 1.0f);
}
}
}
