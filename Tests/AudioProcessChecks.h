#pragma once
#include "StretchChecks.h"
#include "AudioAnalysis.h"

namespace composer
{
// D72: reverse, part gain, normalise and strip silence in the session model and the analysis functions. Reverse
// mirrors the offset, keeps fades and stretch, prepares Tracktion's reversed copy and is one undo step; gains set,
// clamp and reset; the measurements (sample peak, EBU R128 integrated loudness, the peak windows) and the gains and
// kept pieces computed from them; strip silence splits, removes and fades in one undo step; everything survives
// save and reopen. The rendered checks are TransportTests --audio-process.
struct AudioProcessChecks
{
    static bool near(double a, double b, double tolerance = 1.0e-6) { return std::abs(a - b) <= tolerance; }
    using View = ProjectSession::AudioPartView;
    static View view(ProjectSession& session, const juce::ValueTree& part) { return *session.audioPart(part); }

    // A 32-bit float file whose samples are `sample(channel, seconds)`.
    template <typename Sample>
    static juce::File writeFloat(const juce::File& file, double rate, int channels, double seconds, Sample sample)
    {
        file.deleteFile();
        juce::AudioBuffer<float> audio(channels, static_cast<int>(std::lround(rate * seconds)));
        for (int c = 0; c < channels; ++c)
            for (int i = 0; i < audio.getNumSamples(); ++i) audio.setSample(c, i, sample(c, i / rate));
        std::unique_ptr<juce::OutputStream> stream(file.createOutputStream().release());
        juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(stream.get(), rate, static_cast<unsigned int>(channels), 32, {}, 0));
        require(writer != nullptr, "D72 a float wave writer");
        stream.release();
        require(writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples()), "D72 write the fixture");
        return file;
    }
    // Three phrases of a 440 Hz sine at amplitude 0.25 (−12.04 dBFS): 0.5–1.5 s, 2.5–3.5 s, 4.5–5.5 s; digital
    // silence between them. Six seconds, stereo, 48 kHz.
    static juce::File phrases(const juce::File& file)
    {
        return writeFloat(file, 48000, 2, 6.0, [](int, double t)
        {
            const bool sounding = (t >= 0.5 && t < 1.5) || (t >= 2.5 && t < 3.5) || (t >= 4.5 && t < 5.5);
            return sounding ? 0.25f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * 440.0 * t)) : 0.0f;
        });
    }
    static audioAnalysis::Measurement measure(const audioAnalysis::Region& region)
    {
        std::atomic<bool> cancel { false };
        std::atomic<float> progress { 0 };
        return audioAnalysis::measure(region, cancel, progress);
    }
    static audioAnalysis::Region region(ProjectSession& session, const juce::ValueTree& part)
    {
        const auto regions = session.audioAnalysisRegions({ part });
        require(regions.size() == 1 && regions.front().first == part, "D72 the part has a region");
        return regions.front().second;
    }
    static void waitPrepared(ProjectSession& session, const juce::ValueTree& part)
    {
        const auto until = juce::Time::getMillisecondCounterHiRes() + 30000;
        // The reversed file reads as ready before Tracktion's job has finished with it on this thread; an edit that
        // drops the clip then cancels the job mid-call and asserts, so the job is waited for too.
        const auto rendering = [&] { return session.audioPart(part)->preparing || session.engine->getRenderManager().getNumJobs() > 0; };
        while (rendering() && juce::Time::getMillisecondCounterHiRes() < until)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
        require(!rendering(), "D72 the reversed audio is prepared");
    }

    static void run(const juce::File& directory)
    {
        directory.createDirectory();
        functions();
        measurements(directory);
        sessionEdits(directory);
        renderJobLifetime(directory);
        std::cout << "PASS: D72 strip silence, normalise, reverse (session)\n";
    }

    // A render job (a reversed copy) is never deleted while the background pool still holds it: dropped before it starts,
    // while it waits in the queue, while it runs, and after it completes.
    static void renderJobLifetime(const juce::File& directory)
    {
        using RenderManager = tracktion::engine::RenderManager;
        struct Log { std::atomic<int> runs { 0 }, deleted { 0 }, deletedInPool { 0 }; juce::WaitableEvent entered, release { true }; };
        struct Job final : RenderManager::Job
        {
            Job(tracktion::engine::Engine& e, Log& l) : RenderManager::Job(e, tracktion::engine::AudioFile(e)), log(l) {}
            ~Job() override
            {
                if (engine.getBackgroundJobs().getPool().contains(this)) ++log.deletedInPool;
                ++log.deleted;
            }
            bool setUpRender() override { ++log.runs; log.entered.signal(); log.release.wait(10000); return true; }
            bool renderNextBlock() override { return true; }
            bool completeRender() override { return true; }
            Log& log;
        };
        struct Blocker final : juce::ThreadPoolJob
        {
            explicit Blocker(juce::WaitableEvent& e) : ThreadPoolJob("Blocker"), release(e) {}
            JobStatus runJob() override { release.wait(10000); return jobHasFinished; }
            juce::WaitableEvent& release;
        };
        ProjectSession session(directory.getChildFile("RenderJobs"));
        require(session.newComposition().wasOk(), "D72 render job fixture");
        auto& engine = *session.engine;
        auto& pool = engine.getBackgroundJobs().getPool();
        const auto pumpUntil = [](auto done)
        {
            for (int i = 0; i < 500 && !done(); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
            return done();
        };
        require(pumpUntil([&] { return pool.getNumJobs() == 0; }), "D72 the pool is idle");

        // Every pool thread is held, so a job that is queued stays queued.
        for (const bool started : { false, true })
        {
            Log log;
            juce::WaitableEvent release { true };
            const auto threads = pool.getNumThreads();
            for (int i = 0; i < threads; ++i) pool.addJob(new Blocker(release), true);
            RenderManager::Job::Ptr job = new Job(engine, log);
            const bool queued = !started || pumpUntil([&] { return pool.contains(job.get()); });
            job = nullptr;
            const bool deleted = pumpUntil([&] { return log.deleted == 1; });
            const auto inPool = log.deletedInPool.load();
            log.release.signal();
            if (inPool == 0) release.signal(); // otherwise a thread would run the freed job
            require(inPool == 0, "D72 a cancelled job leaves the pool before it is deleted");
            require(queued && deleted, "D72 a cancelled job is deleted");
            require(pumpUntil([&] { return pool.getNumJobs() == 0; }) && log.runs == 0, "D72 a cancelled job never runs");
        }
        for (const bool cancelled : { true, false })
        {
            Log log;
            RenderManager::Job::Ptr job = new Job(engine, log);
            require(pumpUntil([&] { return log.runs == 1; }), "D72 the job runs");
            if (cancelled) job = nullptr;
            juce::MessageManager::getInstance()->runDispatchLoopUntil(150);
            require(log.deleted == 0, "D72 a running job is not deleted");
            log.release.signal();
            require(pumpUntil([&] { return pool.getNumJobs() == 0 && engine.getRenderManager().getNumJobs() == 0; }), "D72 the job ends");
            job = nullptr;
            require(pumpUntil([&] { return log.deleted == 1; }) && log.deletedInPool == 0, "D72 a job that ran is deleted outside the pool");
        }
    }

    // The gains and kept pieces as pure functions of measurements.
    static void functions()
    {
        using namespace audioAnalysis;
        const auto made = [](float peak, float lufs, double seconds)
        {
            Measurement m;
            m.valid = true;
            m.peak = peak;
            m.lufs = lufs;
            m.loudnessValid = lufs > -70;
            m.seconds = seconds;
            return m;
        };
        NormaliseSettings s;
        auto g = normaliseGains({ made(0.5f, -20, 2), made(0.25f, -30, 2) }, s);
        require(g.size() == 2 && near(g[0].db, -1 - gainToDb(0.5), 1.0e-6) && near(g[1].db, -1 - gainToDb(0.25), 1.0e-6)
                && near(g[0].peakAfter, -1, 1.0e-6), "D72 Peak, each part: each part reaches -1 dBFS");
        s.scope = Scope::together;
        g = normaliseGains({ made(0.5f, -20, 2), made(0.25f, -30, 2) }, s);
        require(near(g[0].db, g[1].db) && near(g[0].db, -1 - gainToDb(0.5), 1.0e-6), "D72 Peak, together: the loudest peak reaches the target, one gain");
        s.mode = Mode::loudness;
        g = normaliseGains({ made(0.5f, -20, 2), made(0.25f, -30, 2) }, s);
        const auto mean = 10.0 * std::log10((std::pow(10.0, -2.0) + std::pow(10.0, -3.0)) / 2.0);
        require(near(g[0].db, -23 - mean, 1.0e-6) && near(g[1].db, g[0].db), "D72 Loudness, together: the duration-weighted power mean reaches the target");
        s.scope = Scope::each;
        g = normaliseGains({ made(0.5f, -20, 2), made(0.25f, -30, 2) }, s);
        require(near(g[0].db, -3) && near(g[1].db, 7) && near(g[1].peakAfter, gainToDb(0.25) + 7, 1.0e-6), "D72 Loudness, each part");
        s.mode = Mode::peak;
        g = normaliseGains({ made(0.001f, -80, 2), made(0.0f, -100, 2) }, s);
        require(g[0].clamped && near(g[0].db, 24) && g[1].silent && !g[1].clamped && near(g[1].db, 0), "D72 a gain past +24 dB clamps; silence is left alone");

        // Kept pieces from 10 ms windows: sound in windows 50-149, 250-349; silence elsewhere; 400 windows.
        Measurement m;
        m.valid = true;
        m.windowSeconds = 0.01;
        m.windows.assign(400, 0.0f);
        for (int i = 50; i < 150; ++i) m.windows[static_cast<size_t>(i)] = 0.5f;
        for (int i = 250; i < 350; ++i) m.windows[static_cast<size_t>(i)] = 0.5f;
        StripSettings strip;
        auto kept = keptRanges(m, 1.0, 4.0, strip);
        require(kept.size() == 2 && near(kept[0].getStart(), 0.49) && near(kept[0].getEnd(), 1.55) && near(kept[1].getStart(), 2.49)
                && near(kept[1].getEnd(), 3.55), "D72 two pieces with 10 ms pre-roll and 50 ms post-roll");
        kept = keptRanges(m, 2.0, 8.0, strip);
        require(kept.size() == 2 && near(kept[0].getStart(), 0.99) && near(kept[1].getEnd(), 7.05), "D72 a stretched part maps windows through its stretch");
        strip.minimumSilence = 1.5;
        kept = keptRanges(m, 1.0, 6.0, strip);
        require(kept.size() == 1 && near(kept[0].getStart(), 0) && near(kept[0].getEnd(), 3.55),
                "D72 a gap shorter than the minimum silence is kept (between the pieces and at the start); a longer tail goes");
        strip.minimumSilence = 0.6;
        kept = keptRanges(m, 1.0, 4.0, strip);
        require(kept.size() == 2 && near(kept[0].getStart(), 0) && near(kept[1].getEnd(), 4.0), "D72 short silence at the part's edges is kept too");
        strip.minimumSilence = 2.0;
        kept = keptRanges(m, 1.0, 4.0, strip);
        require(keepsWhole(kept, 4.0), "D72 no silence long enough: the part stays whole");
        strip = {};
        strip.preRoll = 0.6;
        kept = keptRanges(m, 1.0, 4.0, strip);
        require(kept.size() == 2 && near(kept[0].getStart(), 0) && near(kept[1].getStart(), 1.9), "D72 pre-roll never leaves the part");
        strip.preRoll = 1.0;
        strip.postRoll = 0.5;
        kept = keptRanges(m, 1.0, 4.0, strip);
        require(kept.size() == 1, "D72 pieces whose rolls meet join");
        strip = {};
        strip.thresholdDb = -3;
        require(keptRanges(m, 1.0, 4.0, strip).empty(), "D72 nothing above the threshold: no piece");
    }

    static void measurements(const juce::File& directory)
    {
        using namespace audioAnalysis;
        const auto sources = directory.getChildFile("MeasureSources");
        sources.createDirectory();
        const auto file = phrases(sources.getChildFile("Phrases.wav"));
        Region whole { file, 0, 6, 1, false };
        auto m = measure(whole);
        require(m.valid && near(m.peak, 0.25, 1.0e-3) && near(m.seconds, 6.0, 1.0e-3) && near(m.windowSeconds, 0.001, 1.0e-9)
                && m.windows.size() == 6000, "D72 sample peak and one window per millisecond");
        auto kept = keptRanges(m, 1.0, 6.0, {});
        require(kept.size() == 3 && near(kept[0].getStart(), 0.49, 0.002) && near(kept[0].getEnd(), 1.55, 0.002)
                && near(kept[2].getStart(), 4.49, 0.002) && near(kept[2].getEnd(), 5.55, 0.002), "D72 three phrases are three pieces");
        // A sub-region and a reversed one: the windows run in playing order.
        Region later { file, 2.0, 6.0, 1, false };
        kept = keptRanges(measure(later), 1.0, 4.0, {});
        require(kept.size() == 2 && near(kept[0].getStart(), 0.49, 0.002), "D72 a trimmed region starts at its own offset");
        Region backwards { file, 0.0, 5.0, 1, true };
        kept = keptRanges(measure(backwards), 1.0, 5.0, {});
        require(kept.size() == 3 && near(kept[0].getStart(), 0, 0.002) && near(kept[0].getEnd(), 0.55, 0.002) && near(kept[1].getStart(), 1.49, 0.002),
                "D72 a reversed region plays its last phrase first");
        Region silent { file, 5.6, 6.0, 1, false };
        m = measure(silent);
        require(m.valid && m.peak == 0 && !m.loudnessValid && keptRanges(m, 1, 0.4, {}).empty(), "D72 digital silence: no peak, no loudness, no piece");

        // EBU R128: a 997 Hz mono sine at amplitude 0.5 reads about -9.0 LUFS (0 dBFS reads -3.01).
        const auto tone = writeFloat(sources.getChildFile("Tone.wav"), 48000, 1, 5.0, [](int, double t)
        { return 0.5f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * 997.0 * t)); });
        m = measure({ tone, 0, 5, 1, false });
        require(m.loudnessValid && near(m.lufs, -3.01 + gainToDb(0.5), 0.2), "D72 integrated loudness of a known tone");

        // A job measures several regions off the message thread; destroying one cancels it.
        {
            Job job({ whole, later });
            const auto until = juce::Time::getMillisecondCounterHiRes() + 10000;
            while (!job.done() && juce::Time::getMillisecondCounterHiRes() < until) juce::Thread::sleep(5);
            require(job.done() && job.results().size() == 2 && near(job.results()[1].seconds, 4.0, 1.0e-3) && near(job.progress(), 1.0f),
                    "D72 the job measures every region");
        }
        {
            Job cancelled({ whole, whole, whole });
        }
    }

    static void sessionEdits(const juce::File& directory)
    {
        const auto sources = directory.getChildFile("ProcessSources");
        sources.createDirectory();
        const auto file = phrases(sources.getChildFile("Phrases.wav"));
        ProjectSession session(directory.getChildFile("Process"));
        require(session.newComposition().wasOk() && session.addAudioTrack().wasOk(), "D72 audio fixture");
        const auto track = session.selectedTrackIdentity();
        require(session.importAudio({ file }, track, 0.0).wasOk(), "D72 import");
        AudioEditingChecks::finish(session);
        auto part = AudioEditingChecks::audioParts(session).front().identity;
        juce::ValueTree partWhole;
        const auto midiPart = [&]
        {
            require(session.addPart(0, 0, 4).wasOk(), "D72 a MIDI part");
            for (const auto& p : session.parts()) if (!p.audio) return p.identity;
            return juce::ValueTree();
        }();
        require(!session.canProcessAudioParts({ midiPart }) && session.canProcessAudioParts({ midiPart, part }), "D72 only audio parts are processed");
        require(!view(session, part).reversed && near(view(session, part).gainDb, 0), "D72 an imported part plays forward at 0 dB");

        // ---- Reverse: the visible region backwards; fades, stretch and gain stay ----
        const auto bps = session.beatAtSeconds(1.0);
        require(session.trimPartStart(part, bps).wasOk() && session.resizePart(part, 3.0 * bps).wasOk()
                && session.setAudioFade(part, true, 0.2).wasOk(), "D72 a part showing 1-4 s of its file, fade in 0.2 s");
        require(session.reverseAudioParts({ part, midiPart }).wasOk(), "D72 Reverse");
        {
            const auto v = view(session, part);
            const auto r = region(session, part);
            require(v.reversed && near(v.startSeconds, 1) && near(v.lengthSeconds, 3) && near(v.offsetSeconds, 2) && near(v.fadeInSeconds, 0.2),
                    "D72 the position and fade stay; the offset mirrors (6 - 1 - 3 = 2 s into the reversed file)");
            require(r.reversed && near(r.fileFrom, 1) && near(r.fileTo, 4), "D72 the part still plays 1-4 s of its file, backwards");
        }
        waitPrepared(session, part);
        require(session.undo() && !view(session, part).reversed && near(view(session, part).offsetSeconds, 1), "D72 Reverse is one undo step");
        require(session.redo() && view(session, part).reversed && near(view(session, part).offsetSeconds, 2), "D72 redo");
        // Reverse a stretched part: the stretch stays and the same file region plays.
        require(session.stretchParts({ part }, 2.0, false).wasOk(), "D72 stretch the reversed part to 200 %");
        {
            const auto r = region(session, part);
            require(r.reversed && near(r.fileFrom, 1) && near(r.fileTo, 4) && near(r.stretch, 2), "D72 a stretched reversed part plays the same file region");
            require(session.reverseAudioParts({ part }).wasOk() && !view(session, part).reversed && near(view(session, part).stretch, 2)
                    && near(region(session, part).fileFrom, 1) && near(region(session, part).fileTo, 4), "D72 a second Reverse returns it forward, stretch kept");
        }
        require(session.undo() && session.undo(), "D72 back to the reversed part at 100 %");
        waitPrepared(session, part);

        // ---- Gain ----
        require(!session.canResetAudioPartGain({ part }), "D72 nothing to reset at 0 dB");
        const auto gains = audioAnalysis::normaliseGains({ measure(region(session, part)) }, {});
        require(near(gains[0].db, -1 - audioAnalysis::gainToDb(0.25), 0.01), "D72 Peak -1 dBFS asks +11.04 dB");
        require(session.setAudioPartGains({ { part, gains[0].db } }).wasOk() && near(view(session, part).gainDb, gains[0].db, 1.0e-4)
                && session.canResetAudioPartGain({ part }), "D72 Normalise sets the part's gain");
        require(session.setAudioPartGains({ { part, 40.0 } }).wasOk() && near(view(session, part).gainDb, 24, 1.0e-4), "D72 a gain clamps to +24 dB");
        require(session.undo() && near(view(session, part).gainDb, gains[0].db, 1.0e-4) && session.undo() && near(view(session, part).gainDb, 0),
                "D72 each Normalise is one undo step");
        require(session.redo() && session.resetAudioPartGain({ part, midiPart }).wasOk() && near(view(session, part).gainDb, 0)
                && session.resetAudioPartGain({ part }).failed(), "D72 Reset Part Gain");
        require(session.undo() && near(view(session, part).gainDb, gains[0].db, 1.0e-4), "D72 Reset Part Gain is one undo step");

        // ---- Save and reopen ----
        const auto song = directory.getChildFile("Processed.composer");
        require(session.save(song).wasOk(), "D72 save");
        // Saving moves the media, which starts a new reverse. A Tracktion job cancelled before its start message is
        // delivered still runs, unlisted, and fights the next job for the same file, so this one finishes first.
        waitPrepared(session, part);
        {
            ProjectSession reopened(directory.getChildFile("ProcessReopen"));
            require(reopened.open(song).wasOk(), "D72 reopen");
            const auto again = AudioEditingChecks::audioParts(reopened).front().identity;
            const auto v = view(reopened, again);
            require(v.reversed && near(v.offsetSeconds, 2) && near(v.gainDb, gains[0].db, 1.0e-4) && near(v.fadeInSeconds, 0.2), "D72 reverse and gain survive reopen");
        }

        // ---- Strip silence, on a second, whole import of the file ----
        require(session.importAudio({ file }, track, 40.0).wasOk(), "D72 import again at beat 40");
        AudioEditingChecks::finish(session);
        for (const auto& p : AudioEditingChecks::audioParts(session)) if (p.identity != part) partWhole = p.identity;
        session.deleteParts({ part });
        part = partWhole;
        require(!view(session, part).reversed && near(view(session, part).lengthSeconds, 6) && near(view(session, part).offsetSeconds, 0),
                "D72 a whole forward part");
        require(session.setAudioPartGains({ { part, -3.0 } }).wasOk() && session.setAudioFade(part, true, 0.3).wasOk()
                && session.setAudioFade(part, false, 0.4).wasOk(), "D72 a part with a gain and fades");
        audioAnalysis::StripSettings strip;
        auto kept = audioAnalysis::keptRanges(measure(region(session, part)), 1.0, 6.0, strip);
        const auto base = view(session, part).startSeconds;
        require(session.stripSilence({ { part, kept } }, strip.fadeIn, strip.fadeOut).wasOk(), "D72 Strip silence");
        {
            const auto pieces = AudioEditingChecks::audioParts(session);
            require(pieces.size() == 3, "D72 three pieces");
            std::vector<View> v;
            for (const auto& p : pieces) v.push_back(view(session, p.identity));
            std::sort(v.begin(), v.end(), [](const View& a, const View& b) { return a.startSeconds < b.startSeconds; });
            require(near(v[0].startSeconds - base, 0.49, 0.002) && near(v[0].lengthSeconds, 1.06, 0.003) && near(v[0].offsetSeconds, v[0].startSeconds - base)
                    && near(v[2].startSeconds + v[2].lengthSeconds - base, 5.55, 0.002), "D72 the pieces stay where their audio was");
            require(near(v[0].fadeInSeconds, 0.005) && near(v[0].fadeOutSeconds, 0.005) && near(v[1].fadeInSeconds, 0.005) && near(v[2].fadeOutSeconds, 0.005),
                    "D72 every new edge gets the call-out's fades");
            require(std::all_of(v.begin(), v.end(), [](const View& x) { return near(x.gainDb, -3, 1.0e-4) && !x.reversed; }), "D72 each piece keeps the gain");
            require(session.selectedArrangementParts().size() == 3, "D72 the pieces are selected");
        }
        require(session.undo() && AudioEditingChecks::audioParts(session).size() == 1 && near(view(session, part).lengthSeconds, 6)
                && near(view(session, part).fadeInSeconds, 0.3), "D72 Strip silence is one undo step");
        // A piece at the part's start keeps the part's own fade in; at its end, the fade out.
        require(session.stripSilence({ { part, { { 0.0, 1.55 }, { 4.49, 6.0 } } } }, 0.01, 0.02).wasOk(), "D72 pieces at both edges");
        {
            auto pieces = AudioEditingChecks::audioParts(session);
            std::sort(pieces.begin(), pieces.end(), [](const PartInfo& a, const PartInfo& b) { return a.start < b.start; });
            const auto first = view(session, pieces[0].identity), last = view(session, pieces[1].identity);
            require(pieces.size() == 2 && near(first.fadeInSeconds, 0.3) && near(first.fadeOutSeconds, 0.02) && near(last.fadeInSeconds, 0.01)
                    && near(last.fadeOutSeconds, 0.4), "D72 the part's own fades stay at its own edges");
        }
        require(session.undo(), "D72 undo");
        require(session.stripSilence({ { part, {} } }, 0, 0).wasOk() && AudioEditingChecks::audioParts(session).empty(), "D72 an entirely silent part is removed");
        require(session.undo() && AudioEditingChecks::audioParts(session).size() == 1, "D72 undo restores it");
        require(session.stripSilence({ { part, { { 0.0, 6.0 } } } }, 0, 0).wasOk() && AudioEditingChecks::audioParts(session).size() == 1
                && near(view(session, part).fadeInSeconds, 0.3), "D72 a part with no silence is unchanged");
        // A reversed part's pieces stay reversed and play their own regions.
        require(session.reverseAudioParts({ part }).wasOk(), "D72 reverse the whole part");
        waitPrepared(session, part);
        kept = audioAnalysis::keptRanges(measure(region(session, part)), 1.0, 6.0, strip);
        require(kept.size() == 3 && near(kept[0].getStart(), 0.49, 0.002), "D72 the reversed part's first phrase (the file's last) starts at 0.5 s minus pre-roll");
        require(session.stripSilence({ { part, kept } }, strip.fadeIn, strip.fadeOut).wasOk(), "D72 strip the reversed part");
        {
            auto pieces = AudioEditingChecks::audioParts(session);
            require(pieces.size() == 3, "D72 three reversed pieces");
            for (const auto& p : pieces)
            {
                const auto r = region(session, p.identity);
                const auto m = measure(r);
                require(view(session, p.identity).reversed && m.peak > 0.24f && audioAnalysis::keepsWhole(audioAnalysis::keptRanges(m, 1, r.partSeconds(), strip), r.partSeconds()),
                        "D72 each reversed piece is reversed and plays one phrase");
            }
        }
    }
};
}
