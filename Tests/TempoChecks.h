#pragma once
// D139: the tempo written from a transcription (Spec D139 › Tempo › Writing): a click track imported off the grid,
// transcribed by a fake engine (a note on every click), then written with Constant + warp, Constant without warp and
// Follow the audio. Checks the map, the part's move to a bar line, the warp markers, the notes and the one undo step.
#include "TranscriptionChecks.h"

namespace composer
{
namespace tempoChecks
{
using namespace transcription;

// Clicks at tempo(beat) BPM from `start`, every fourth accented; returns the click times.
inline std::vector<double> writeClicks(const juce::File& file, double start, int count, const std::function<double(int)>& tempo)
{
    constexpr double rate = 48000;
    std::vector<double> times;
    auto time = start;
    for (int k = 0; k < count; ++k) { times.push_back(time); time += 60.0 / tempo(k); }
    juce::AudioBuffer<float> audio(1, static_cast<int>((time + 1.0) * rate));
    audio.clear();
    for (size_t k = 0; k < times.size(); ++k)
        for (int i = 0; i < static_cast<int>(0.03 * rate); ++i)
            audio.setSample(0, static_cast<int>(times[k] * rate) + i, static_cast<float>((k % 4 == 0 ? 0.8 : 0.4)
                * std::sin(juce::MathConstants<double>::twoPi * 1000.0 * i / rate) * std::exp(-i / (0.006 * rate))));
    juce::WavAudioFormat format;
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream(file.createOutputStream().release());
    auto writer = format.createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(rate).withNumChannels(1).withBitsPerSample(24));
    require(writer != nullptr && writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples()), "D139 click fixture written");
    return times;
}

struct Case
{
    std::unique_ptr<ProjectSession> session;
    juce::ValueTree audio;
    double startBeat = 0;
    std::vector<double> clicks;
    std::vector<std::pair<juce::ValueTree, Result>> found;
};

inline Case transcribe(const juce::File& directory, const juce::String& name, const std::function<double(int)>& tempo,
                       const Settings& settings)
{
    Case c;
    c.session = std::make_unique<ProjectSession>(directory.getChildFile(name));
    require(c.session->newComposition().wasOk() && c.session->addAudioTrack().wasOk(), "D139 an audio track");
    const auto file = directory.getChildFile(name + ".wav");
    c.clicks = writeClicks(file, 0.4, 96, tempo);
    require(c.session->importAudio({ file }, c.session->selectedTrackIdentity(), 4.3).wasOk(), "D139 import off the grid");
    for (int i = 0; i < 10000 && !c.session->updateAudioImport(); ++i) juce::Thread::sleep(2);
    const auto regions = c.session->audioAnalysisRegions(c.session->selectedArrangementParts());
    require(regions.size() == 1, "D139 the click part");
    c.audio = regions.front().first;
    c.startBeat = 4.3;
    auto engine = std::make_unique<transcriptionChecks::FakeEngine>();
    for (const auto t : c.clicks) engine->notes.push_back({ t, t + 0.1, 60, 0, 0 });
    transcription::Job job(std::move(engine), { regions.front().second }, settings, directory.getChildFile("Analyses"));
    transcriptionChecks::wait(job);
    require(job.outcome().wasOk(), "D139 the job runs");
    c.found = { { c.audio, job.results().front() } };
    return c;
}

// The project beat at `seconds` (the map is monotonic).
inline double beatAt(const ProjectSession& session, double seconds)
{
    double lo = 0, hi = 4096;
    for (int i = 0; i < 80; ++i) { const auto mid = 0.5 * (lo + hi); (session.secondsAtBeat(mid) < seconds ? lo : hi) = mid; }
    return 0.5 * (lo + hi);
}

inline double partSeconds(const ProjectSession& session, const juce::ValueTree& part)
{
    for (const auto& info : session.parts())
        if (info.identity == part) return session.secondsAtBeat(info.start);
    return -1;
}

inline void checkConstant(const juce::File& directory, bool warp)
{
    Settings settings;
    settings.tempo.set = true;
    settings.tempo.warp = warp;
    auto c = transcribe(directory, warp ? "ConstantWarp" : "Constant", [](int k) { return 80.0 + 2.0 * std::sin(2 * M_PI * k / 32.0); }, settings);
    const auto& beats = c.found.front().second.beats;
    require(beats.times.size() >= 90 && beats.downbeat == 0, "D139 the job finds the beats and the accented downbeat");
    auto& s = *c.session;
    const auto before = s.tempoPoints();
    const auto start = partSeconds(s, c.audio);
    Writing writing;
    writing.settings = settings;
    require(s.addTranscription(c.found, writing).wasOk(), "D139 the transcription with the tempo is added");
    const auto summary = writing.tempoSummary;
    std::cout << "D139 " << summary << "\n";
    const auto map = s.tempoPoints();
    const auto bar = std::find_if(map.begin(), map.end(), [](const auto& p) { return std::abs(p.bpm - 80.0) < 1e-9; });
    require(bar != map.end() && std::abs(std::fmod(bar->beat, 4.0)) < 1e-6, "D139 Constant: 80 BPM from a bar line");
    const auto moved = partSeconds(s, c.audio);
    std::vector<double> fromDownbeat;
    for (const auto t : beats.times) fromDownbeat.push_back(t - beats.times.front());
    const auto offset = tempoAnalysis::fit(fromDownbeat, tempoAnalysis::Mode::constant, true, 4).offset;
    require(std::abs(moved + beats.times.front() + offset - s.secondsAtBeat(bar->beat)) < 1e-3 && moved >= start
            && moved - start < 4 * 60.0 / 120, "D139 the part moves less than a bar so its fitted first downbeat is on the first bar line after its start");
    require(summary.contains("80 BPM") && summary.contains("4/4"), "D139 the summary names the tempo and the meter");
    const auto midi = s.selectedArrangementParts();
    require(midi.size() == 1, "D139 one MIDI part");
    const auto notes = s.notes(midi.front());
    double partBeat = 0;
    for (const auto& info : s.parts()) if (info.identity == midi.front()) partBeat = info.start;
    if (warp)
    {
        const auto markers = s.warpMarkers(c.audio);
        require(markers.size() + 2 >= beats.times.size(), "D139 a warp marker on every beat");
        double worst = 0;
        for (size_t k = 0; k < notes.size() && k < beats.times.size(); ++k)
            worst = std::max(worst, std::abs(partBeat + notes[k].value.start - (bar->beat + static_cast<double>(k))));
        require(worst < 0.03, "D139 warped: each note on its beat of the grid");
    }
    else
    {
        require(s.warpMarkers(c.audio).empty(), "D139 not warped: no marker");
        double worst = 0;
        for (size_t k = 0; k < notes.size(); ++k)
            worst = std::max(worst, std::abs(partBeat + notes[k].value.start - beatAt(s, moved + c.clicks[k])));
        require(worst < 0.01, "D139 not warped: the notes keep their real times");
    }
    require(s.undo() && s.tempoPoints() == before && std::abs(partSeconds(s, c.audio) - start) < 1e-6 && s.warpMarkers(c.audio).empty(),
            "D139 one undo step restores the map, the part and its warp");
}

inline void checkFollow(const juce::File& directory)
{
    Settings settings;
    settings.tempo.set = true;
    settings.tempo.mode = tempoAnalysis::Mode::follow;
    auto c = transcribe(directory, "Follow", [](int k) { return 80.0 + 30.0 * k / 96.0 + 3.0 * std::sin(2 * M_PI * k / 24.0); }, settings);
    auto& s = *c.session;
    Writing writing;
    writing.settings = settings;
    require(s.addTranscription(c.found, writing).wasOk(), "D139 Follow is added");
    const auto summary = writing.tempoSummary;
    std::cout << "D139 " << summary << "\n";
    const auto& beats = c.found.front().second.beats;
    const auto moved = partSeconds(s, c.audio);
    const auto map = s.tempoPoints();
    require(map.size() >= beats.times.size() - static_cast<size_t>(beats.downbeat), "D139 Follow: a tempo point per beat");
    const auto first = std::round(beatAt(s, moved + beats.times[static_cast<size_t>(beats.downbeat)]));
    double worst = 0;
    for (size_t k = static_cast<size_t>(beats.downbeat); k < beats.times.size(); ++k)
        worst = std::max(worst, std::abs(s.secondsAtBeat(first + static_cast<double>(k - static_cast<size_t>(beats.downbeat))) - (moved + beats.times[k])));
    std::cout << "D139 Follow: worst beat " << juce::roundToInt(worst * 1000) << " ms\n";
    require(worst <= 0.020, "D139 Follow: every beat of the grid within 20 ms of the audio's");
    require(s.warpMarkers(c.audio).empty(), "D139 Follow does not warp");
}
}

inline void checkTranscriptionTempo(const juce::File& directory)
{
    directory.createDirectory();
    tempoChecks::checkConstant(directory, true);
    tempoChecks::checkConstant(directory, false);
    tempoChecks::checkFollow(directory);
}
}
