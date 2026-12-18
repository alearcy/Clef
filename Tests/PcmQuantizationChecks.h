#pragma once
// F16: PCM quantization and TPDF dither in renderExport::finish. The integer words of WAV and AIFF files are
// decoded from their bytes here, independently of JUCE's readers; FLAC words come from libFLAC through JUCE's
// integer read (lossless, left-aligned). Silence, distribution, interchannel correlation, very low tones, both
// rails and undithered rounding are measured on the delivered files. Included by RenderPlaybackChecks.h.
#include "RenderExport.h"
#include <cmath>
#include <map>

namespace
{
namespace f16
{
namespace rx = composer::renderExport;

juce::File writeFloatWave(const juce::File& file, const std::vector<std::vector<float>>& channels, double rate = 48000)
{
    juce::AudioBuffer<float> audio(static_cast<int>(channels.size()), static_cast<int>(channels.front().size()));
    for (int c = 0; c < audio.getNumChannels(); ++c)
        std::copy(channels[static_cast<size_t>(c)].begin(), channels[static_cast<size_t>(c)].end(), audio.getWritePointer(c));
    juce::WavAudioFormat format;
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream(file.createOutputStream().release());
    auto writer = format.createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(rate).withNumChannels(audio.getNumChannels())
        .withBitsPerSample(32).withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    check(writer != nullptr && writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples()), "F16 a float source");
    return file;
}

juce::uint32 le(const juce::uint8* p, int n) { juce::uint32 v = 0; for (int i = n - 1; i >= 0; --i) v = (v << 8) | p[i]; return v; }
juce::uint32 be(const juce::uint8* p, int n) { juce::uint32 v = 0; for (int i = 0; i < n; ++i) v = (v << 8) | p[i]; return v; }

int signExtend(juce::uint32 v, int bits) { return static_cast<int>(v << (32 - bits)) >> (32 - bits); }

// Sample words per channel, as signed integers of the file's word length.
std::vector<std::vector<int>> words(const juce::File& file, rx::Format format, int expectedBits)
{
    std::vector<std::vector<int>> out;
    if (format == rx::Format::flac)
    {
        juce::FlacAudioFormat flac;
        std::unique_ptr<juce::AudioFormatReader> reader(flac.createReaderFor(file.createInputStream().release(), true));
        check(reader != nullptr && static_cast<int>(reader->bitsPerSample) == expectedBits, "F16 a FLAC file of the asked word length");
        const auto channels = static_cast<int>(reader->numChannels);
        const auto frames = static_cast<int>(reader->lengthInSamples);
        out.assign(static_cast<size_t>(channels), std::vector<int>(static_cast<size_t>(frames)));
        std::vector<int*> dest;
        for (auto& c : out) dest.push_back(c.data());
        check(reader->read(dest.data(), channels, 0, frames, false), "F16 FLAC integer read");
        for (auto& c : out) for (auto& w : c) w >>= 32 - expectedBits;
        return out;
    }
    juce::MemoryBlock data;
    check(file.loadFileAsData(data), "F16 load the delivered file");
    const auto* bytes = static_cast<const juce::uint8*>(data.getData());
    const auto size = data.getSize();
    const bool wav = format == rx::Format::wav;
    int channels = 0, bits = 0;
    const juce::uint8* samples = nullptr;
    size_t sampleBytes = 0;
    for (size_t at = 12; at + 8 <= size;)
    {
        const juce::String id(reinterpret_cast<const char*>(bytes + at), 4);
        const auto length = static_cast<size_t>(wav ? le(bytes + at + 4, 4) : be(bytes + at + 4, 4));
        const auto* body = bytes + at + 8;
        if (wav && id == "fmt ") { channels = static_cast<int>(le(body + 2, 2)); bits = static_cast<int>(le(body + 14, 2)); }
        if (wav && id == "data") { samples = body; sampleBytes = length; }
        if (!wav && id == "COMM") { channels = static_cast<int>(be(body, 2)); bits = static_cast<int>(be(body + 6, 2)); }
        if (!wav && id == "SSND") { const auto offset = be(body, 4); samples = body + 8 + offset; sampleBytes = length - 8 - offset; }
        at += 8 + length + (length & 1);
    }
    check(samples != nullptr && channels > 0 && bits == expectedBits, "F16 a PCM file of the asked word length");
    const int width = bits / 8;
    const auto frames = sampleBytes / static_cast<size_t>(width * channels);
    out.assign(static_cast<size_t>(channels), std::vector<int>(frames));
    for (size_t f = 0; f < frames; ++f)
        for (int c = 0; c < channels; ++c)
        {
            const auto* p = samples + (f * static_cast<size_t>(channels) + static_cast<size_t>(c)) * static_cast<size_t>(width);
            out[static_cast<size_t>(c)][f] = signExtend(wav ? le(p, width) : be(p, width), bits);
        }
    return out;
}

struct Format { rx::Format format; int bits; juce::String name; };

const std::vector<Format>& formats()
{
    static const std::vector<Format> all { { rx::Format::wav, 16, "WAV 16" }, { rx::Format::wav, 24, "WAV 24" },
                                           { rx::Format::aiff, 16, "AIFF 16" }, { rx::Format::aiff, 24, "AIFF 24" },
                                           { rx::Format::flac, 16, "FLAC 16" }, { rx::Format::flac, 24, "FLAC 24" } };
    return all;
}

std::vector<std::vector<int>> deliver(const juce::File& source, const juce::File& folder, const Format& f, bool dither, juce::uint32 seed = 7)
{
    rx::Settings s;
    s.format = f.format;
    s.bitDepth = f.bits;
    s.dither = dither;
    const auto out = folder.getChildFile("f16" + juce::String(f.format == rx::Format::wav ? ".wav" : f.format == rx::Format::aiff ? ".aif" : ".flac"));
    check(rx::finish(source, out, s, 0, {}, seed).wasOk(), ("F16 finish " + f.name).toRawUTF8());
    return words(out, f.format, f.bits);
}

void checkSilence(const juce::File& folder)
{
    constexpr int frames = 1 << 20; // at least one million samples per channel
    const auto silent = writeFloatWave(folder.getChildFile("f16-silent.wav"), { std::vector<float>(frames), std::vector<float>(frames) });
    for (const auto& f : formats())
    {
        const auto w = deliver(silent, folder, f, true);
        check(w.size() == 2 && static_cast<int>(w[0].size()) == frames, ("F16 frame count " + f.name).toRawUTF8());
        double meanOf[2] {}, rmsOf[2] {};
        for (int c = 0; c < 2; ++c)
        {
            std::map<int, int> histogram;
            double sum = 0, squares = 0;
            for (const auto v : w[static_cast<size_t>(c)]) { sum += v; squares += static_cast<double>(v) * v; ++histogram[v]; }
            meanOf[c] = sum / frames;
            rmsOf[c] = std::sqrt(squares / frames);
            // Round-to-nearest TPDF on silence: -1, 0 and +1 with probabilities 1/8, 3/4 and 1/8.
            const auto share = [&](int v) { return static_cast<double>(histogram[v]) / frames; };
            const auto label = f.name + " channel " + juce::String(c) + ": mean " + juce::String(meanOf[c], 5) + " LSB, RMS " + juce::String(rmsOf[c], 5)
                               + ", shares " + juce::String(share(-1), 4) + "/" + juce::String(share(0), 4) + "/" + juce::String(share(1), 4);
            std::cout << "F16 " << label << "\n";
            check(std::abs(meanOf[c]) < 0.01, ("F16 mean below 0.01 LSB " + label).toRawUTF8());
            check(std::abs(rmsOf[c] - 0.5) < 0.02, ("F16 RMS within 0.02 LSB of 0.5 " + label).toRawUTF8());
            check(histogram.size() == 3 && std::abs(share(-1) - 0.125) < 0.003 && std::abs(share(1) - 0.125) < 0.003 && std::abs(share(0) - 0.75) < 0.003,
                  ("F16 triangular distribution " + label).toRawUTF8());
        }
        double cross = 0;
        for (int i = 0; i < frames; ++i) cross += (w[0][static_cast<size_t>(i)] - meanOf[0]) * (w[1][static_cast<size_t>(i)] - meanOf[1]);
        const auto correlation = cross / frames / (rmsOf[0] * rmsOf[1]);
        check(std::abs(correlation) < 0.01, ("F16 independent channels " + f.name + " r=" + juce::String(correlation, 5)).toRawUTF8());
        const auto undithered = deliver(silent, folder, f, false);
        for (const auto& c : undithered)
            check(std::all_of(c.begin(), c.end(), [](int v) { return v == 0; }), ("F16 undithered digital silence " + f.name).toRawUTF8());
    }
    // The same seed delivers the same words.
    check(deliver(silent, folder, formats()[0], true, 3) == deliver(silent, folder, formats()[0], true, 3), "F16 a fixed seed is repeatable");
    std::cout << "F16 silence PASS\n";
}

void checkLowTone(const juce::File& folder)
{
    // A 1 kHz tone of a quarter step: dither keeps it (TPDF makes the quantizer linear on average); without
    // dither it rounds to silence. Amplitude by projection on the tone's sine and cosine.
    constexpr int frames = 1 << 20;
    constexpr double rate = 48000, hertz = 1000;
    for (const auto& f : formats())
    {
        const double step = 1.0 / static_cast<double>(1 << (f.bits - 1));
        std::vector<float> tone(frames);
        for (int i = 0; i < frames; ++i) tone[static_cast<size_t>(i)] = static_cast<float>(0.25 * step * std::sin(2 * juce::MathConstants<double>::pi * hertz * i / rate));
        const auto source = writeFloatWave(folder.getChildFile("f16-tone.wav"), { tone }, rate);
        const auto w = deliver(source, folder, f, true)[0];
        double s = 0, c = 0, sum = 0;
        for (int i = 0; i < frames; ++i)
        {
            const double phase = 2 * juce::MathConstants<double>::pi * hertz * i / rate;
            s += w[static_cast<size_t>(i)] * std::sin(phase);
            c += w[static_cast<size_t>(i)] * std::cos(phase);
            sum += w[static_cast<size_t>(i)];
        }
        const double amplitude = 2.0 * std::hypot(s, c) / frames;
        check(std::abs(amplitude - 0.25) < 0.01 && std::abs(sum / frames) < 0.01,
              ("F16 a quarter-step tone survives dither " + f.name + " amplitude " + juce::String(amplitude, 4) + " LSB").toRawUTF8());
        const auto plain = deliver(source, folder, f, false)[0];
        check(std::all_of(plain.begin(), plain.end(), [](int v) { return v == 0; }), ("F16 undithered, a quarter step rounds to zero " + f.name).toRawUTF8());
    }
    std::cout << "F16 low tone PASS\n";
}

void checkRoundingAndRails(const juce::File& folder)
{
    for (const auto& f : formats())
    {
        const double step = 1.0 / static_cast<double>(1 << (f.bits - 1));
        const int top = (1 << (f.bits - 1)) - 1, bottom = -(1 << (f.bits - 1));
        // Undithered: centred rounding to the nearest step, and both rails clamped without wrapping.
        const std::vector<double> in { 0.4, 0.6, -0.4, -0.6, 1.4, -1.6, 100.49, -100.51 };
        const std::vector<int> expected { 0, 1, 0, -1, 1, -2, 100, -101 };
        std::vector<float> samples;
        for (const auto v : in) samples.push_back(static_cast<float>(v * step));
        for (const float rail : { 1.0f, -1.0f, 1.5f, -1.5f, 0.9999999f, -0.9999999f }) samples.push_back(rail);
        const auto source = writeFloatWave(folder.getChildFile("f16-rails.wav"), { samples });
        const auto w = deliver(source, folder, f, false)[0];
        for (size_t i = 0; i < expected.size(); ++i)
            check(w[i] == expected[i], ("F16 round to the nearest step " + f.name + " " + juce::String(in[i]) + " -> " + juce::String(w[i])).toRawUTF8());
        const auto railAt = [&](size_t i) { return w[expected.size() + i]; };
        check(railAt(0) == top && railAt(1) == bottom && railAt(2) == top && railAt(3) == bottom,
              ("F16 the rails clamp " + f.name + " " + juce::String(railAt(0)) + " " + juce::String(railAt(1))).toRawUTF8());
        check(railAt(4) >= top - 2 && railAt(5) <= bottom + 2, ("F16 just inside the rails " + f.name).toRawUTF8());
        // Dithered at the rails: still clamped, never wrapped to the other sign.
        std::vector<float> rails(4096);
        for (size_t i = 0; i < rails.size(); ++i) rails[i] = i % 2 == 0 ? 1.0f : -1.0f;
        const auto railSource = writeFloatWave(folder.getChildFile("f16-rails-dither.wav"), { rails });
        const auto d = deliver(railSource, folder, f, true)[0];
        bool held = true;
        for (size_t i = 0; i < d.size(); ++i) held = held && (i % 2 == 0 ? d[i] >= top - 1 : d[i] <= bottom + 1);
        check(held, ("F16 dithered rails never wrap " + f.name).toRawUTF8());
    }
    std::cout << "F16 rounding and rails PASS\n";
}

void checkPcmQuantization(const juce::File& folder)
{
    checkSilence(folder);
    checkLowTone(folder);
    checkRoundingAndRails(folder);
}
}
}
