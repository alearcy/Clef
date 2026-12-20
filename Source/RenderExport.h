#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_data_structures/juce_data_structures.h>
#include <atomic>
#include <optional>
#include <vector>

// D80 render: the settings of one render, their presets, file names and the finishing stage (gain, dither,
// encoding). Tracktion renders each file in 32-bit float; this stage turns the set of float files into the
// chosen format. Message or worker thread; nothing here touches the Edit.
namespace composer::renderExport
{
enum class RangeKind { project, loop, selection, markers };
enum class Format { wav, aiff, flac, mp3 };
enum class Normalise { off, peak, lufs };

struct Settings
{
    bool mix = true;
    juce::StringArray sources; // track ids (Tracktion item ids) and visual folder ids, in tree order
    RangeKind range = RangeKind::project;
    double tailSeconds = 2.0;
    bool realTime = false;
    Format format = Format::wav;
    int bitDepth = 24;          // 16 or 24, also 32-bit float for WAV. Ignored for MP3.
    double sampleRate = 0;      // 0: the project's (the device rate)
    int mp3Kbps = 320;
    Normalise normalise = Normalise::off;
    double peakTarget = -1.0;   // dBFS
    bool truePeak = false;      // peak mode measures true peak
    double lufsTarget = -23.0;
    double ceiling = -1.0;      // LUFS mode true-peak ceiling, dBTP
    bool commonGain = true;
    bool dither = false;
    juce::String folder;        // empty: <project folder>/Renders
    juce::String pattern { "$project - $range - $source" };
    bool importTracks = false, reveal = true;

    bool operator==(const Settings&) const = default;
    juce::ValueTree toTree(const juce::Identifier& type) const;
    static Settings fromTree(const juce::ValueTree&);
};

inline constexpr double maximumTail = 30.0;
inline const juce::StringArray rates { "44100", "48000", "88200", "96000" };

juce::String extension(Format);
juce::String formatName(Format);
// Only the WAV writer supports float. MP3 has no bit depth.
bool bitDepthAllowed(Format, int bits);
// Dither applies to 16 and 24-bit PCM only.
bool ditherApplies(Format, int bits);

// The values a file name pattern expands. `$index` is the track's number in the arrangement (0 for the mix).
struct Tokens { juce::String project, range, source; int index = 0; juce::Time when; };
// The file name for a pattern, without extension, with characters a file name cannot hold replaced by `_`.
juce::String expand(const juce::String& pattern, const Tokens&);

// The LAME encoder the render may use for MP3: Settings › Audio's path, else the usual Homebrew and /usr/local
// installs. Invalid when none is found.
juce::File lameExecutable(const juce::String& configuredPath);

// One measured float file.
// `invalid`: samples that were NaN or infinite in the rendered audio (F18); they are measured and delivered as silence.
struct Measure { float samplePeakDb = -100, truePeakDb = -100, integratedLufs = -100; juce::int64 invalid = 0; };
std::optional<Measure> measure(const juce::File& floatFile);

// The gain (dB) each file of a set gets. `reference` is the mix's index in the set, or -1 (the loudest file is
// the reference). Per file: each reaches the target. Common: one gain, the reference reaching the target, lowered
// so no file passes the peak (peak mode) or true-peak (LUFS mode) ceiling.
std::vector<double> gainsFor(const Settings&, const std::vector<Measure>&, int reference);

// Resamples a 32-bit float WAV file to `targetSampleRate` into `targetFloat` (32-bit float WAV).
juce::Result resample(const juce::File& sourceFloat, const juce::File& targetFloat, double targetSampleRate,
                      const std::atomic<bool>* cancelled = nullptr);

// Writes `floatFile` as `target` in the chosen format with `gainDb` applied and TPDF dither when it applies;
// Publish only a verified sibling by atomic rename. Failure leaves an existing target untouched.
juce::Result finish(const juce::File& floatFile, const juce::File& target, const Settings&, double gainDb,
                    const juce::File& lame, juce::uint32 seed, const std::atomic<bool>* cancelled = nullptr);
}
