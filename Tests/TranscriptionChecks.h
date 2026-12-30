#pragma once
// D131, D139: the pure analysis, the job with a fake engine (analyse, then decode) and the insertion in the document.
#include "DettatoRuntime.h"
#include "TranscriptionJob.h"
#include "TranscriptionViews.h"

namespace composer
{
namespace transcriptionChecks
{
using namespace transcription;

inline void wait(const Job& job)
{
    for (int i = 0; i < 6000 && !job.done(); ++i) juce::Thread::sleep(10);
    require(job.done(), "D131 the job finishes");
}

struct FakeAnalysis final : Analysis
{
    size_t samples = 0, drumSamples = 0;
    juce::File folder;
    size_t bytes() const override { return samples * sizeof(float); }
};

struct FakeEngine final : TranscriptionBackend
{
    std::vector<Note> notes;
    bool fail = false;
    std::shared_ptr<Settings> decoded = std::make_shared<Settings>(); // what decode was given
    juce::Result load(const std::atomic<bool>&) override { return juce::Result::ok(); }
    juce::Result analyse(const Audio& audio, const juce::File& folder, const std::atomic<bool>&,
                         const std::function<void(float)>& progress, std::shared_ptr<Analysis>& out) override
    {
        progress(1.0f);
        if (fail) return juce::Result::fail("engine failure");
        auto analysis = std::make_shared<FakeAnalysis>();
        analysis->samples = audio.samples.size();
        analysis->drumSamples = audio.drumSamples.size();
        analysis->folder = folder;
        out = std::move(analysis);
        return juce::Result::ok();
    }
    juce::Result decode(const Analysis&, const Settings& settings, const std::atomic<bool>&, std::vector<Note>& out) override
    {
        *decoded = settings;
        out = notes;
        return juce::Result::ok();
    }
};

// Two seconds at 48 kHz: the first quiet (-20 dB against the second), then loud.
inline juce::File writeSteps(const juce::File& file)
{
    juce::AudioBuffer<float> audio(1, 96000);
    for (int i = 0; i < audio.getNumSamples(); ++i)
        audio.setSample(0, i, (i < 48000 ? 0.05f : 0.5f) * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * 440 * i / 48000)));
    juce::WavAudioFormat format;
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream(file.createOutputStream().release());
    auto writer = format.createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(48000).withNumChannels(1).withBitsPerSample(24));
    require(writer != nullptr && writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples()), "D131 fixture written");
    return file;
}

// C4 E4 G4 C5, one a second from 0.5 s, struck and decaying: the engine hears synthetic steady tones as nothing.
inline juce::File writeStruck(const juce::File& file)
{
    constexpr double rate = 48000;
    juce::AudioBuffer<float> audio(1, static_cast<int>(5 * rate));
    audio.clear();
    const double frequencies[] { 261.63, 329.63, 392.0, 523.25 };
    for (int note = 0; note < 4; ++note)
        for (int i = 0; i < static_cast<int>(0.9 * rate); ++i)
        {
            const auto time = i / rate;
            double value = 0;
            for (int h = 1; h <= 11; ++h)
                value += std::sin(juce::MathConstants<double>::twoPi * frequencies[note] * h * std::sqrt(1 + 0.0004 * h * h) * time)
                    * std::exp(-time * (2 + 1.2 * h)) / std::pow(h, 1.2);
            audio.setSample(0, static_cast<int>((0.5 + note) * rate) + i,
                            static_cast<float>(0.25 * std::min(1.0, time / 0.005) * value));
        }
    juce::WavAudioFormat format;
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream(file.createOutputStream().release());
    auto writer = format.createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(rate).withNumChannels(1).withBitsPerSample(24));
    require(writer != nullptr && writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples()), "D131 struck fixture written");
    return file;
}

inline void checkNotes()
{
    const auto result = cleaned({ { 1.0, 2.0, 60, 9, 0 }, { 1.02, 2.0, 60, 15, 0 }, { 2.0, 2.0, 62, 9, 0 },
                                  { 3.0, 5.0, 64, 9, 0 }, { 4.0, 4.5, 64, 9, 0 }, { 1.2, 1.5, 60, 15, 0 } });
    require(result.size() == 5 && result[0].instrument == 9 && result[1].instrument == 15,
            "D131 a note doubled within 50 ms stays on the instrument with more notes");
    require(std::abs(result[2].offset - 2.05) < 1.0e-9, "D131 an empty note lasts 50 ms");
    require(std::abs(result[3].offset - 4.0) < 1.0e-9, "D131 a note ends where the next on its pitch starts");
}

// D139: D131's downloaded models are found, by name, for removal; other files are not counted.
inline void checkOldModels(const juce::File& directory)
{
    const auto folder = directory.getChildFile("Models");
    folder.createDirectory();
    require(TranscriptionSettingsPage::oldModelBytes(folder) == 0, "D139 no old models");
    require(folder.getChildFile("other.txt").replaceWithText("kept"), "D139 old models fixture");
    require(TranscriptionSettingsPage::oldModelBytes(folder) == 0, "D139 only MuScriptor models count");
    require(folder.getChildFile("muscriptor-medium-f16.gguf").replaceWithText("not really a model"), "D139 old models fixture");
    require(TranscriptionSettingsPage::oldModelBytes(folder) == 18, "D139 the old models' size");
}

// The level over time as marks and hairpins, on an envelope of 10 ms hops.
inline void checkDynamics()
{
    const auto levels = [](std::initializer_list<std::pair<double, double>> segments)
    {
        std::vector<float> env;
        for (const auto& [seconds, db] : segments)
            for (int i = 0; i < static_cast<int>(seconds / envelopeHop); ++i) env.push_back(static_cast<float>(db));
        return env;
    };
    const std::vector<Note> held { { 0.0, 4.0, 60, 9, 100 } };
    auto ramp = levels({ { 1.0, -20 } });
    for (int i = 0; i < 200; ++i) ramp.push_back(static_cast<float>(-20.0 + i * 0.1));
    for (const auto db : levels({ { 1.0, 0 } })) ramp.push_back(db);
    const auto crescendo = dynamicsOf(held, ramp);
    require(crescendo.size() == 3 && crescendo[0].value == 2 && crescendo[1].hairpin() && crescendo[1].value == 0
            && crescendo[1].length >= 1.0 && crescendo[2].value == 6, "D131 a slow rise is p, crescendo, ff");
    const auto sudden = dynamicsOf(held, levels({ { 1.0, -20 }, { 3.0, 0 } }));
    require(sudden.size() == 2 && sudden[0].value == 2 && sudden[1].value == 6 && std::abs(sudden[1].time - 1.0) < 0.4,
            "D131 a sudden change is one mark");
    const auto accent = dynamicsOf(held, levels({ { 1.5, -10 }, { 0.1, 0 }, { 2.4, -10 } }));
    require(accent.size() == 1 && accent[0].value == 4, "D131 an accent makes no mark");
    require(merged({ { 0, 0, 2 }, { 0.5, 0, 4 }, { 2, 0, 4 }, { 3, 1, 0 }, { 4, 0, 6 } }, 1.0)
                == std::vector<Dynamic> { { 0.5, 0, 4 }, { 3, 1, 0 }, { 4, 0, 6 } }, "D131 close and repeated marks merged");
}

inline void checkAudio(const juce::File& directory)
{
    const std::atomic<bool> go { false };
    const audioAnalysis::Region region { writeSteps(directory.getChildFile("steps.wav")), 0.5, 2.0, 1.0, false };
    std::vector<float> samples, drums;
    require(readRegion(region, go, samples, &drums).wasOk() && samples.size() == 24000 && drums.size() == 66150,
            "D131 the trimmed region at 16 kHz, and at 44.1 kHz for the drum model (D139)");
    auto reversed = region;
    reversed.reversed = true;
    std::vector<float> backwards;
    require(readRegion(reversed, go, backwards).wasOk() && std::abs(backwards[0]) < 1.0f
            && envelope(backwards, modelSampleRate).front() > envelope(samples, modelSampleRate).front() + 15.0f,
            "D131 a reversed part is heard backwards");

    auto engine = std::make_unique<FakeEngine>();
    engine->notes = { { 0.1, 0.4, 60, 9, 0 }, { 1.0, 1.4, 62, 9, 0 }, { 1.2, 1.3, 38, drumKit, 77 } };
    const auto decoded = engine->decoded;
    auto stretched = region;
    stretched.stretch = 2.0;
    Settings settings;
    settings.drums = true;
    settings.onset = 0.5;
    Job job(std::move(engine), { stretched }, settings, directory.getChildFile("Analyses"));
    wait(job);
    require(job.outcome().wasOk() && job.results().size() == 1 && job.analyses().size() == 1, "D131 the job returns the part");
    const auto& analysis = dynamic_cast<const FakeAnalysis&>(*job.analyses().front());
    require(analysis.samples == 24000 && analysis.drumSamples == 66150 && analysis.folder.isAChildOf(directory.getChildFile("Analyses")),
            "D139 the engine gets the audio at both rates and a folder for its analysis");
    require(*decoded == settings, "D139 the settings reach the decode");
    const auto& result = job.results().front();
    require(result.notes.size() == 3 && std::abs(result.notes[0].onset - 0.2) < 1.0e-9, "D131 times follow the part's stretch");
    require(result.notes[2].instrument == drumKit && result.notes[2].velocity == 77, "D139 a drum hit keeps the drum model's velocity");
    require(std::abs(result.notes[1].velocity - 120) <= 3 && std::abs(result.notes[0].velocity - 65) <= 4,
            "D131 velocity follows the audio level (-20 dB is 55 steps)");
    require(result.dynamics.size() == 2 && result.dynamics[0].value == 2 && result.dynamics[1].value == 6
            && std::abs(result.dynamics[0].time - 0.2) < 1.0e-6 && std::abs(result.dynamics[1].time - 2.0) < 0.15,
            "D131 the audio level as notation dynamics: p, then ff");

    auto failing = std::make_unique<FakeEngine>();
    failing->fail = true;
    Job broken(std::move(failing), { region }, {}, directory.getChildFile("Analyses"));
    wait(broken);
    require(broken.outcome().failed() && broken.results().empty() && broken.analyses().empty(), "D131 a failure gives no results");
}

inline void checkDocument(const juce::File& directory)
{
    ProjectSession session(directory.getChildFile("Transcription"));
    require(session.newComposition().wasOk() && session.addAudioTrack().wasOk(), "D131 an audio track");
    require(session.importAudio({ directory.getChildFile("steps.wav") }, session.selectedTrackIdentity(), 4.0).wasOk(), "D131 import");
    for (int i = 0; i < 10000 && !session.updateAudioImport(); ++i) juce::Thread::sleep(2);
    const auto regions = session.audioAnalysisRegions(session.selectedArrangementParts());
    require(regions.size() == 1, "D131 the selected audio part's region");
    const auto audio = regions.front().first;
    const auto tracks = session.trackNames().size();
    const auto parts = session.parts().size();
    transcription::Result nothing;
    transcription::Writing writing;
    require(session.addTranscription({ { audio, nothing } }, writing).failed() && session.trackNames().size() == tracks
            && session.parts().size() == parts, "D131 no notes changes nothing");
    transcription::Result found;
    found.notes = { { 0.5, 1.0, 60, 9, 100 }, { 0.5, 1.5, 48, 11, 60 }, { 1.9, 9.0, 62, 9, 90 } };
    found.dynamics = { { 0.0, 0, 2 }, { 0.25, 0, 4 }, { 0.5, 1.0, 0 }, { 1.5, 0, 6 } };
    require(session.addTranscription({ { audio, found } }, writing).wasOk(), "D131 the transcription is added");
    require(session.trackNames().size() == tracks + 2 && session.parts().size() == parts + 2, "D131 one track and part per instrument");
    const auto selected = session.selectedArrangementParts();
    require(selected.size() == 2, "D131 the new parts are selected");
    for (const auto& part : session.parts())
    {
        if (std::find(selected.begin(), selected.end(), part.identity) == selected.end()) continue;
        require(std::abs(part.start - 4.0) < 1.0e-6 && std::abs(part.length - 4.0) < 1.0e-6, "D131 at the audio part's position and length");
        const std::vector<dynamics::Mark> expected { { 0.5, 0.0, 4 }, { 1.0, 2.0, 0 }, { 3.0, 0.0, 6 } };
        const auto marks = session.scoreDynamics(part.identity);
        require(marks.size() == 3 && std::equal(marks.begin(), marks.end(), expected.begin(), [](const auto& a, const auto& b)
                { return std::abs(a.beat - b.beat) < 1.0e-6 && std::abs(a.length - b.length) < 1.0e-6 && a.value == b.value; }),
                "D131 notation dynamics in beats, marks closer than a beat merged");
        require(session.controllerPoints(part.identity, 1).empty() && session.controllerPoints(part.identity, 7).empty(),
                "D131 no controller is written");
    }
    const auto violin = session.notes(selected.front());
    require(violin.size() == 2 && std::abs(violin[0].value.start - 1.0) < 1.0e-6 && violin[0].value.velocity == 100
            && violin[1].value.start + violin[1].value.duration <= 4.0 + 1.0e-6, "D131 notes in beats, kept inside the part");
    require(session.scoreRollView().dynamicsShown, "D131 the Dynamics lane is shown");
    require(session.undo() && session.trackNames().size() == tracks && session.parts().size() == parts, "D131 one undo step");

    // D139 Adjust: a preview replaces the transcription's tracks in an open undo step; Cancel restores them, Apply is
    // one step.
    using Step = transcription::Writing::Step;
    transcription::Writing first;
    require(session.addTranscription({ { audio, found } }, first).wasOk() && first.tracks.size() == 2 && first.parts.size() == 2,
            "D139 the writing names its tracks and parts");
    const auto names = session.trackNames();
    transcription::Result fewer;
    fewer.notes = { { 0.5, 1.0, 60, 9, 100 } };
    transcription::Writing adjust;
    adjust.step = Step::preview;
    adjust.replace = first.tracks;
    require(session.addTranscription({ { audio, fewer } }, adjust).wasOk() && adjust.previewOpen && adjust.tracks.size() == 1
            && session.trackNames().size() == tracks + 1, "D139 the preview replaces the tracks");
    require(session.addTranscription({ { audio, found } }, adjust).wasOk() && adjust.tracks.size() == 2
            && session.trackNames().size() == tracks + 2, "D139 a second preview replaces the first");
    adjust.step = Step::cancel;
    require(session.addTranscription({}, adjust).wasOk() && !adjust.previewOpen && session.trackNames() == names
            && session.notes(first.parts.front()).size() == 2, "D139 Cancel restores the transcription");
    adjust.step = Step::preview;
    require(session.addTranscription({ { audio, fewer } }, adjust).wasOk(), "D139 a preview before Apply");
    adjust.step = Step::apply;
    require(session.addTranscription({}, adjust).wasOk() && !adjust.previewOpen && session.trackNames().size() == tracks + 1,
            "D139 Apply keeps the preview");
    require(session.undo() && session.trackNames() == names, "D139 Apply is one undo step");
    require(session.undo() && session.trackNames().size() == tracks, "D139 the transcription is its own step");
}

// D139: the kept analyses stay under their limit, oldest first, and a record is found by its MIDI parts.
inline void checkStore()
{
    struct Bytes final : Analysis { size_t n; explicit Bytes(size_t b) : n(b) {} size_t bytes() const override { return n; } };
    Store store(100);
    const auto record = [](size_t bytes, const juce::ValueTree& part)
    {
        Record r;
        r.parts.push_back({ {}, {}, std::make_shared<Bytes>(bytes), {}, {} });
        r.midiParts = { part };
        return r;
    };
    const juce::ValueTree a("A"), b("B"), c("C");
    const auto first = store.add(record(60, a));
    require(store.find(first) != nullptr && store.recordOf(a) != nullptr && store.recordOf(b) == nullptr, "D139 a kept record");
    const auto second = store.add(record(60, b));
    require(store.find(first) == nullptr && store.find(second) != nullptr && store.bytes() == 60, "D139 over the limit the oldest goes");
    store.add(record(200, c));
    require(store.recordOf(c) != nullptr && store.recordOf(b) == nullptr, "D139 one record over the limit is still kept alone");
    store.prune([&](const Record& r) { return r.midiParts.front() != c; });
    require(store.bytes() == 0, "D139 a record whose parts are gone is dropped");
    bool called = false;
    store.decode(42, {}, [&](juce::Result result, std::vector<Result>, double) { called = result.failed(); });
    require(called, "D139 decoding a dropped record fails at once");

    using namespace transcription::macros;
    require(std::abs(onset(0) - 0.60) < 1e-9 && std::abs(onset(50) - 0.25) < 1e-9 && std::abs(onset(100) - 0.08) < 1e-9
            && std::abs(frame(50) - 0.40) < 1e-9 && std::abs(drum(0) - 0.80) < 1e-9 && percentOf(onset(30), onset) == 30
            && percentOf(0.33, onset) == -1, "D139 the macros map to the model's values");
    Settings stored;
    stored.detectInstruments = false; stored.instrument = 61; stored.onset = 0.33; stored.repair = false; stored.shortestNote = 0.06;
    stored.tempo.set = true; stored.tempo.mode = tempoAnalysis::Mode::sections; stored.tempo.warp = false;
    require(settingsFromText(toText(stored)) == stored && settingsFromText("not json") == Settings {}, "D139 the last settings round-trip");
}
// The interface: the question's answers, the strip adding the result, and the Settings page with old models.
// CLEF_SNAPSHOTS=<folder> writes the components as PNG, to compare with UI/Mockups/D131/.
inline void snapshot(juce::Component& view, const juce::String& name)
{
    const auto folder = juce::SystemStats::getEnvironmentVariable("CLEF_SNAPSHOTS", {});
    if (folder.isEmpty()) return;
    const auto file = juce::File(folder).getChildFile(name + ".png");
    file.deleteFile();
    juce::FileOutputStream out(file);
    // On the dialog box's panel colour, as it shows.
    const auto drawn = view.createComponentSnapshot(view.getLocalBounds(), true, 2.0f);
    juce::Image image(juce::Image::ARGB, drawn.getWidth(), drawn.getHeight(), true);
    juce::Graphics g(image);
    g.fillAll(palette::surface);
    g.drawImageAt(drawn, 0, 0);
    juce::PNGImageFormat().writeImageToStream(image, out);
}

inline void checkViews(const juce::File& directory)
{
    style::LookAndFeel look;
    Settings remembered;
    remembered.detectInstruments = false;
    remembered.instrument = 42;
    TranscriptionPanel panel(TranscriptionPanel::Mode::transcribe, remembered, { { "Strings stem", "Brass stem" }, {}, 3, 4 });
    panel.setLookAndFeel(&look);
    panel.setSize(TranscriptionPanel::width, panel.preferredHeight());
    require(!panel.settings().detectInstruments && panel.settings().instrument == 42 && panel.settings().tempo.numerator == 3,
            "D139 the last settings are preselected, the meter is the part's");
    require(panel.macroText(0) == "50 %" && panel.macroText(1) == "50 %" && panel.macroText(2) == "Off" && panel.cleanupShown() == 2,
            "D139 the macros at their defaults");
    snapshot(panel, "dialog");
    {
        // The real dialog box around it, as board 1 shows it.
        juce::Component window;
        window.setSize(1100, 1000);
        auto shown = std::make_shared<TranscriptionPanel>(TranscriptionPanel::Mode::transcribe, Settings {},
                                                          TranscriptionPanel::Context { { "Strings stem", "Brass stem" }, {}, 4, 4 });
        auto box = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle("Transcribe to MIDI")
            .withMessage(juce::String::fromUTF8("Dettato, built in. The settings apply to the 2 selected parts.")).withWidth(720)
            .withContent(shown, shown->preferredHeight()).withButton("Cancel", 0).withButton("Transcribe", 1)
            .withAssociatedComponent(&window), [](int) {});
        window.setLookAndFeel(&look);
        if (auto* dialog = style::Dialog::frontmost())
        {
            require(dialog->box().getWidth() == 720, "D139 the dialog is 720 wide");
            shown->setAdvancedOpen(true);
            require(dialog->box().getHeight() > shown->preferredHeight(), "D139 the box grows with Advanced");
            snapshot(window, "dialog-box");
        }
        window.setLookAndFeel(nullptr);
    }
    panel.sensitivitySlider().setValue(100, juce::sendNotificationSync);
    require(std::abs(panel.settings().onset - 0.08) < 1e-9 && std::abs(panel.settings().secondVoice - 0.3 * 0.08 / 0.25) < 1e-9
            && panel.macroText(0) == "100 %" && panel.advancedField(0)->getText() == "0.08", "D139 a macro drives its values");
    const auto closed = panel.preferredHeight();
    panel.setAdvancedOpen(true);
    require(panel.preferredHeight() > closed, "D139 Advanced opens below the macros");
    panel.advancedField(0)->setText("0.33", false);
    panel.advancedField(0)->onTextChange(); // JUCE posts the change; a test runs it at once
    require(std::abs(panel.settings().onset - 0.33) < 1e-9 && panel.macroText(0) == "Custom", "D139 an Advanced value shows Custom");
    panel.advancedField(8)->setText("0.3", false);
    panel.advancedField(8)->onTextChange();
    require(panel.cleanupShown() == -1, "D139 Clean-up shows no level for a value edited by hand");
    panel.setSize(TranscriptionPanel::width, panel.preferredHeight());
    snapshot(panel, "dialog-advanced");
    panel.reset();
    require(std::abs(panel.settings().onset - 0.25) < 1e-9 && panel.macroText(0) == "50 %" && panel.cleanupShown() == 2
            && panel.settings().instrument == 42, "D139 Reset restores the model's defaults, not the instrument");
    Settings drumsWanted;
    drumsWanted.drums = true;
    require(!TranscriptionPanel(TranscriptionPanel::Mode::transcribe, drumsWanted, { { "a" }, "slow", 4, 4 }).settings().drums,
            "D139 Drums off when a part is below 40 kHz");
    TranscriptionPanel adjustPanel(TranscriptionPanel::Mode::adjust, Settings {}, {});
    adjustPanel.setLookAndFeel(&look);
    adjustPanel.setAdjustLines("You edited the notes of these tracks after transcribing. Apply replaces those edits.",
                               juce::String::fromUTF8("356 notes (were 412) · Cello, Viola"),
                               juce::String::fromUTF8("Tempo from this transcription, kept as it is: 80.0 BPM, steady within ±1.9 BPM → 80 BPM, 4/4."),
                               "Preview updated in 0.4 s.");
    adjustPanel.setSize(TranscriptionPanel::width, adjustPanel.preferredHeight());
    require(adjustPanel.preferredHeight() < closed, "D139 Adjust shows the notes only");
    snapshot(adjustPanel, "adjust");

    ProjectSession session(directory.getChildFile("TranscriptionViews"));
    require(session.newComposition().wasOk() && session.addAudioTrack().wasOk(), "D131 views: an audio track");
    require(session.importAudio({ writeSteps(directory.getChildFile("views.wav")) }, session.selectedTrackIdentity(), 0).wasOk(), "D131 views: import");
    for (int i = 0; i < 10000 && !session.updateAudioImport(); ++i) juce::Thread::sleep(2);
    const auto regions = session.audioAnalysisRegions(session.selectedArrangementParts());
    require(regions.size() == 1, "D131 views: the region");
    const auto before = session.parts().size();

    TranscriptionStrip strip(session);
    strip.setLookAndFeel(&look);
    strip.setSize(900, 40);
    juce::String notice;
    strip.onNotice = [&](juce::String heading, juce::String) { notice = heading; };
    const auto run = [&](std::vector<Note> notes, bool cancel)
    {
        auto engine = std::make_unique<FakeEngine>();
        engine->notes = std::move(notes);
        strip.start(std::make_unique<Job>(std::move(engine), std::vector<audioAnalysis::Region> { regions.front().second },
                                          Settings {}, directory.getChildFile("Analyses")), { regions.front().first }, { "steps" });
        require(strip.running() && strip.isVisible(), "D131 the strip shows while running");
        snapshot(strip, "strip");
        if (cancel) strip.cancel();
        for (int i = 0; i < 2000 && strip.running(); ++i) { juce::Thread::sleep(2); strip.poll(); }
        require(!strip.running() && !strip.isVisible(), "D131 the strip goes away");
    };
    run({ { 0.1, 0.5, 60, 9, 0 } }, true);
    require(session.parts().size() == before && notice.isEmpty(), "D131 cancel changes nothing, silently");
    run({}, false);
    require(session.parts().size() == before && notice == "No notes found", "D131 nothing found is reported");
    notice.clear();
    run({ { 0.1, 0.5, 60, 9, 0 } }, false);
    require(session.parts().size() == before + 1 && notice.isEmpty(), "D131 the result joins the project");

    TranscriptionSettingsPage page(directory.getChildFile("Models"));
    page.setLookAndFeel(&look);
    page.setSize(700, 320);
    require(page.canRemove(), "D139 old models can be removed");
    require(!TranscriptionSettingsPage(directory.getChildFile("NoModels")).canRemove(), "D139 nothing to remove");
    snapshot(page, "settings");
    page.setLookAndFeel(nullptr);
    strip.setLookAndFeel(nullptr);
    adjustPanel.setLookAndFeel(nullptr);
    panel.setLookAndFeel(nullptr);
}
}

inline void checkTranscription(const juce::File& directory)
{
    directory.createDirectory();
    transcriptionChecks::checkNotes();
    transcriptionChecks::checkOldModels(directory);
    transcriptionChecks::checkDynamics();
    transcriptionChecks::checkAudio(directory);
    transcriptionChecks::checkDocument(directory);
    transcriptionChecks::checkStore();
    transcriptionChecks::checkViews(directory);
}

// The real engine on synthesized struck notes: the networks load and hear the four pitches at their times, one
// instrument, and the instrument grouper and the drum model run on the same audio.
inline int checkTranscriptionWeights(const juce::File& directory)
{
    using namespace transcription;
    if (!dettato::Runtime::complete(dettatoModelFolder().getFullPathName().toStdString()))
    {
        std::cout << "SKIP: Dettato's networks are not in " << dettatoModelFolder().getFullPathName() << " (CLEF_DETTATO_MODELS)\n";
        return 77;
    }
    directory.createDirectory();
    const audioAnalysis::Region region { transcriptionChecks::writeStruck(directory.getChildFile("struck.wav")), 0.0, 5.0, 1.0, false };
    Settings piano;
    piano.detectInstruments = false;
    piano.instrument = 0;
    const auto started = juce::Time::getMillisecondCounterHiRes();
    Job job(makeDettatoBackend(), { region }, piano, directory.getChildFile("Analyses"));
    for (int i = 0; i < 50000 && !job.done(); ++i) juce::Thread::sleep(10);
    if (job.done() && job.outcome().failed()) std::cout << job.outcome().getErrorMessage() << "\n";
    require(job.done() && job.outcome().wasOk(), "D139 the engine transcribes");
    const auto& notes = job.results().front().notes;
    const int pitches[] { 60, 64, 67, 72 };
    for (int i = 0; i < 4; ++i)
        require(std::any_of(notes.begin(), notes.end(), [&](const Note& note)
                { return note.pitch == pitches[i] && note.instrument == 0 && std::abs(note.onset - (0.5 + i)) < 0.06; }),
                "D139 the engine hears each note at its time");
    std::cout << "D139 one instrument: " << notes.size() << " note(s) in " << juce::roundToInt(juce::Time::getMillisecondCounterHiRes() - started) << " ms\n";

    Settings detect;
    detect.drums = true;
    Job grouped(makeDettatoBackend(), { region }, detect, directory.getChildFile("Analyses"));
    for (int i = 0; i < 50000 && !grouped.done(); ++i) juce::Thread::sleep(10);
    if (grouped.done() && grouped.outcome().failed()) std::cout << grouped.outcome().getErrorMessage() << "\n";
    require(grouped.done() && grouped.outcome().wasOk(), "D139 the grouper and the drum model run");
    std::set<juce::String> names;
    for (const auto& note : grouped.results().front().notes) names.insert(instrumentName(note.instrument));
    std::cout << "D139 detect instruments: " << grouped.results().front().notes.size() << " note(s) on";
    for (const auto& name : names) std::cout << " " << name;
    std::cout << "\n";

    // Adjust on the kept analysis: a lower sensitivity decodes again without a network pass.
    Store store;
    Record record;
    record.parts.push_back({ {}, region, job.analyses().front(), job.audio().front(), {} });
    const auto id = store.add(std::move(record));
    auto stricter = piano;
    stricter.onset = macros::onset(0);
    bool answered = false;
    juce::Result status = juce::Result::fail("no answer");
    std::vector<Result> again;
    double seconds = 0;
    store.decode(id, stricter, [&](juce::Result r, std::vector<Result> results, double s)
    { answered = true; status = r; again = std::move(results); seconds = s; });
    for (int i = 0; i < 3000 && !answered; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
    require(answered && status.wasOk() && again.size() == 1 && again.front().notes.size() <= notes.size(),
            "D139 Adjust decodes the kept analysis again");
    std::cout << "D139 adjust: " << again.front().notes.size() << " note(s) in " << juce::String(seconds, 2) << " s\n";

    // D154: a control of the Orchestra on a four-minute part, with the notes the clean-up leaves out.
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(region.file));
    juce::AudioBuffer<float> phrase(1, static_cast<int>(reader->lengthInSamples)), whole(1, phrase.getNumSamples() * 48);
    reader->read(&phrase, 0, phrase.getNumSamples(), 0, true, false);
    for (int i = 0; i < 48; ++i) whole.copyFrom(0, i * phrase.getNumSamples(), phrase, 0, 0, phrase.getNumSamples());
    const auto file = directory.getChildFile("four-minutes.wav");
    {
        std::unique_ptr<juce::OutputStream> stream(file.createOutputStream().release());
        auto writer = juce::WavAudioFormat().createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(48000).withNumChannels(1).withBitsPerSample(24));
        require(writer != nullptr && writer->writeFromAudioSampleBuffer(whole, 0, whole.getNumSamples()), "D154 a four-minute part");
    }
    auto live = piano;
    live.leftOut = true;
    Job longer(makeDettatoBackend(), { { file, 0.0, 240.0, 1.0, false } }, live, directory.getChildFile("Analyses"));
    for (int i = 0; i < 50000 && !longer.done(); ++i) juce::Thread::sleep(10);
    require(longer.done() && longer.outcome().wasOk(), "D154 it is transcribed");
    Record part;
    part.parts.push_back({ {}, longer.regions().front(), longer.analyses().front(), longer.audio().front(), {} });
    const auto kept = store.add(std::move(part));
    live.onset = macros::onset(70);
    answered = false;
    store.decode(kept, live, [&](juce::Result r, std::vector<Result> results, double s) { answered = true; status = r; again = std::move(results); seconds = s; });
    for (int i = 0; i < 3000 && !answered; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
    require(answered && status.wasOk() && again.front().notes.size() >= 48 * 4, "D154 its controls decode it again");
    std::cout << "D154 live, four minutes: " << again.front().notes.size() << " note(s), " << again.front().leftOut.size() << " left out, in " << juce::String(seconds, 2) << " s\n";
    require(seconds < 1.0, "D154 within a second");
    return 0;
}
}
