#pragma once
// D146: the choice, the job with a fake engine, the new tracks, the dialog and strip, and the command in the window.
// checkStemWeights runs the real network against Demucs itself.
#include "AudioEditingUIChecks.h"
#include "DemucsParity.h"
#include "StemSeparationViews.h"
#include "TranscriptionChecks.h"

namespace composer
{
struct StemChecks
{
    using Stem = stems::Stem;
    using Choice = stems::Choice;
    using UI = AudioEditingUIChecks;
    static constexpr Choice all { true, true, true, true, true, true };

    // Source s of the network is the mix times (s + 1) / 30: together 0.7 of it, so something is always left over.
    struct FakeEngine final : stems::Backend
    {
        bool fail = false, broken = false;
        std::shared_ptr<std::atomic<int>> windows = std::make_shared<std::atomic<int>>(0), loads = std::make_shared<std::atomic<int>>(0);
        std::function<void()> onWindow;
        static float gain(size_t source) { return static_cast<float>(source + 1) / 30.0f; }
        void load() override { ++*loads; if (fail) throw std::runtime_error("engine failure"); }
        void separate(const std::vector<float>& mix, std::vector<float>& out) override
        {
            ++*windows;
            if (onWindow) onWindow();
            out.resize(mix.size() * demucs::sourceCount);
            for (size_t s = 0; s < demucs::sourceCount; ++s)
                juce::FloatVectorOperations::copyWithMultiply(out.data() + s * mix.size(), mix.data(), broken ? std::numeric_limits<float>::quiet_NaN() : gain(s), static_cast<int>(mix.size()));
        }
    };

    static juce::AudioBuffer<float> read(const juce::File& file, juce::int64 first = 0, juce::int64 count = -1)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
        require(reader != nullptr, "D146 a file is read");
        const auto n = static_cast<int>(count < 0 ? reader->lengthInSamples - first : count);
        juce::AudioBuffer<float> audio(static_cast<int>(reader->numChannels), n);
        reader->read(audio.getArrayOfWritePointers(), audio.getNumChannels(), first, n);
        return audio;
    }
    // Of `got` against `want`, in dB below full scale (the worst sample) or below `want` (its power).
    static double peakError(const juce::AudioBuffer<float>& got, const juce::AudioBuffer<float>& want, float scale = 1.0f, bool relative = false, int margin = 0)
    {
        require(got.getNumChannels() == want.getNumChannels() && got.getNumSamples() == want.getNumSamples(), "D146 the same shape");
        double worst = 0, error = 0, power = 0;
        for (int c = 0; c < got.getNumChannels(); ++c)
            for (int i = margin; i < got.getNumSamples() - margin; ++i)
            {
                const auto w = static_cast<double>(want.getSample(c, i)) * scale, d = got.getSample(c, i) - w;
                worst = std::max(worst, std::abs(d));
                error += d * d;
                power += w * w;
            }
        return relative ? 10 * std::log10((error + 1.0e-30) / (power + 1.0e-30)) : 20 * std::log10(worst + 1.0e-15);
    }
    static juce::AudioBuffer<float> sum(const std::vector<juce::File>& files)
    {
        auto total = read(files.front());
        for (size_t f = 1; f < files.size(); ++f)
        {
            const auto one = read(files[f]);
            for (int c = 0; c < total.getNumChannels(); ++c) total.addFrom(c, 0, one, c, 0, total.getNumSamples());
        }
        return total;
    }
    static void wait(const stems::Job& job)
    {
        for (int i = 0; i < 6000 && !job.done(); ++i) juce::Thread::sleep(5);
        require(job.done(), "D146 the job finishes");
    }

    static void checkChoice()
    {
        require(stems::tracksOf(all) == juce::StringArray { "Vocals", "Drums", "Bass", "Guitar", "Piano", "Other" }, "D146 six stems, no Rest");
        const Choice some { true, true, false, false, false, false };
        require(stems::tracksOf(some) == juce::StringArray { "Vocals", "Drums", "Rest" }, "D146 the stems left out are Rest, last");
        require(stems::choiceFromText(stems::toText(some)) == some && stems::toText(some) == "110000", "D146 the choice is remembered");
        for (const auto* text : { "", "000000", "11", "11x000" }) require(stems::choiceFromText(text) == all, "D146 an unreadable choice is every stem");
    }

    static void checkJob(const juce::File& directory)
    {
        constexpr juce::int64 plenty = juce::int64(1) << 40;
        const auto folder = directory.getChildFile("Work");
        struct Case { double rate; int channels; double seconds, from, to; Choice choice; };
        const Case cases[] {
            { 44100, 2, 3.0, 0.0, 3.0, all },
            { 48000, 2, 14.0, 0.50001, 13.2, { true, true, false, false, false, false } }, // three windows
            { 44100, 1, 3.0, 0.25, 2.75, { false, false, true, false, false, true } },
            { 96000, 2, 2.0, 0.1, 1.9, { true, false, false, false, false, false } } };
        for (const auto& test : cases)
        {
            const auto file = AudioEditingChecks::writeWave(directory.getChildFile("source.wav"), test.rate, test.channels, test.seconds);
            stems::Job job(std::make_unique<FakeEngine>(), { { file, test.from, test.to, 1.0, false } }, test.choice, folder, plenty);
            wait(job);
            require(job.outcome().wasOk(), job.outcome().getErrorMessage().toRawUTF8());
            const auto& result = job.results().front();
            const auto names = stems::tracksOf(test.choice);
            require(static_cast<int>(result.files.size()) == names.size() && result.rate == test.rate, "D146 one file per track at the file's rate");
            require(result.first == static_cast<juce::int64>(std::floor(test.from * test.rate + 1.0e-3))
                    && std::abs(static_cast<double>(result.first + result.count) - test.to * test.rate) <= 1.0, "D146 whole samples around the range");
            const auto original = read(file, result.first, result.count);
            const auto error = peakError(sum(result.files), original);
            require(error < -90, ("D146 the stems add up to the original (" + juce::String(error, 1) + " dBFS)").toRawUTF8());
            // Each chosen stem but Other, which takes the leftovers, is its source of the network. Demucs takes the mix's
            // mean away before the network and gives it back to every source.
            double mean = 0;
            for (int c = 0; c < original.getNumChannels(); ++c)
                for (int n = 0; n < original.getNumSamples(); ++n) mean += original.getSample(c, n);
            mean /= static_cast<double>(original.getNumChannels()) * original.getNumSamples();
            const size_t sources[] { demucs::vocals, demucs::drums, demucs::bass, demucs::guitar, demucs::piano };
            for (size_t i = 0, track = 0; i < 5; ++i)
                if (test.choice[i])
                {
                    const auto gain = FakeEngine::gain(sources[i]);
                    juce::AudioBuffer<float> want(original);
                    want.applyGain(gain);
                    for (int c = 0; c < want.getNumChannels(); ++c)
                        juce::FloatVectorOperations::add(want.getWritePointer(c), static_cast<float>(mean * (1 - gain)), want.getNumSamples());
                    const auto off = peakError(read(result.files[track++]), want, 1.0f, true, 512); // the resampler rings where the range is cut
                    require(off < -80, ("D146 a stem is its source, in place (" + juce::String(off, 1) + " dB at " + juce::String(test.rate) + " Hz)").toRawUTF8());
                }
        }
        require(!folder.exists(), "D146 the job's folder goes with it");

        const auto file = AudioEditingChecks::writeWave(directory.getChildFile("source.wav"), 44100, 2, 20.0);
        const audioAnalysis::Region region { file, 0, 20, 1, false };
        const auto failing = [&](std::unique_ptr<FakeEngine> engine, juce::int64 bytes, const char* expected)
        {
            stems::Job job(std::move(engine), { region }, all, folder, bytes);
            wait(job);
            require(job.outcome().failed() && job.outcome().getErrorMessage().contains(expected) && job.results().empty() && !folder.exists(), expected);
        };
        auto engine = std::make_unique<FakeEngine>();
        engine->fail = true;
        failing(std::move(engine), plenty, "engine failure");
        engine = std::make_unique<FakeEngine>();
        engine->broken = true;
        failing(std::move(engine), plenty, "no usable audio");
        engine = std::make_unique<FakeEngine>();
        const auto loads = engine->loads;
        failing(std::move(engine), 20 << 20, "not enough disk space");
        require(*loads == 0, "D146 the disk is checked before the network loads");
        {
            engine = std::make_unique<FakeEngine>();
            const auto windows = engine->windows;
            juce::WaitableEvent reached, go;
            engine->onWindow = [&] { reached.signal(); go.wait(5000); };
            stems::Job job(std::move(engine), { region }, all, folder, plenty);
            require(reached.wait(20000), "D146 the network runs");
            job.requestCancel();
            go.signal();
            wait(job);
            require(job.outcome().failed() && *windows == 1 && !folder.exists(), "D146 cancel stops at the next window and leaves no file");
        }
    }

    static std::vector<PartInfo> partsOn(ProjectSession& session, const juce::ValueTree& track)
    {
        std::vector<PartInfo> result;
        for (const auto& part : session.parts()) if (session.trackIdentity(part.track) == track) result.push_back(part);
        return result;
    }
    static juce::ValueTree import(ProjectSession& session, const juce::String& track, const juce::File& file)
    {
        require(session.addAudioTrack().wasOk() && session.renameTrack(session.selectedTrackIdentity(), track).wasOk(), "D146 an audio track");
        const auto identity = session.selectedTrackIdentity();
        require(session.importAudio({ file }, identity, 0).wasOk(), "D146 import");
        AudioEditingChecks::finish(session);
        return identity;
    }
    static std::vector<stems::Separated> separate(ProjectSession& session, const std::vector<stems::Source>& sources, const Choice& choice,
                                                  std::unique_ptr<stems::Job>& job)
    {
        std::vector<audioAnalysis::Region> regions;
        for (const auto& source : sources) regions.push_back(source.region);
        job = std::make_unique<stems::Job>(std::make_unique<FakeEngine>(), regions, choice, session.stemWorkFolder(), juce::int64(1) << 40);
        wait(*job);
        require(job->outcome().wasOk(), job->outcome().getErrorMessage().toRawUTF8());
        return job->results();
    }
    // What a part plays, before stretch and gain.
    static std::vector<float> heard(ProjectSession& session, const juce::ValueTree& part)
    {
        const auto regions = session.audioAnalysisRegions({ part });
        require(regions.size() == 1, "D146 a part's region");
        std::vector<float> samples;
        require(transcription::readRegion(regions.front().second, std::atomic<bool> { false }, samples).wasOk(), "D146 a part is read");
        return samples;
    }
    static void requireSameSound(ProjectSession& session, const juce::ValueTree& original, const std::vector<juce::ValueTree>& parts)
    {
        const auto want = heard(session, original);
        std::vector<float> total(want.size());
        for (const auto& part : parts)
        {
            auto one = heard(session, part);
            require(std::abs(static_cast<int>(one.size()) - static_cast<int>(want.size())) <= 1, "D146 a stem plays as much of the file");
            one.resize(want.size());
            juce::FloatVectorOperations::add(total.data(), one.data(), static_cast<int>(one.size()));
        }
        // Resampled from the ends of their own files, the last samples differ.
        std::vector<float> a(total.begin() + 64, total.end() - 64), b(want.begin() + 64, want.end() - 64);
        const auto error = demucs::parity::errorDb(a, b);
        require(error < -55, ("D146 the stems' parts play the original's audio at its place (" + juce::String(error, 1) + " dB)").toRawUTF8());
    }

    static void checkDocument(const juce::File& directory)
    {
        ProjectSession session(directory.getChildFile("Stems"));
        require(session.newComposition().wasOk(), "D146 a composition");
        const auto song = import(session, "Suno", AudioEditingChecks::writeWave(directory.getChildFile("Suno mix.wav"), 48000, 2, 6.0));
        const auto room = import(session, "Room", AudioEditingChecks::writeWave(directory.getChildFile("Room.wav"), 44100, 1, 4.0));
        const auto colour = juce::Colour(0xff5e8f62);
        require(session.setTrackColour(song, colour).wasOk() && session.setTrackGainDb(song, -3.0).wasOk() && session.setTrackPan(song, 0.25).wasOk()
                && session.createFolder("Reference", { song }).wasOk(), "D146 the original's channel");
        require(session.addBusTrack().wasOk(), "D146 a bus");
        const auto bus = session.selectedTrackIdentity();
        require(session.setTrackOutput(song, bus).wasOk(), "D146 the original plays into a bus");

        // Three parts of one file: trimmed with gain, fades and a gain curve; reversed and stretched; plain.
        auto part = partsOn(session, song).front();
        require(session.splitParts({ part.identity }, { 4.0, 8.0 }, false).wasOk(), "D146 three parts");
        auto parts = partsOn(session, song);
        const auto first = parts[0].identity, second = parts[1].identity, third = parts[2].identity;
        require(session.trimPartStart(first, 0.313).wasOk() && session.setAudioPartGains({ { first, 4.0 } }).wasOk()
                && session.setAudioFade(first, true, 0.1).wasOk() && session.setAudioFade(first, false, 0.2).wasOk()
                && session.setAudioFadeShape({ first }, ProjectSession::FadeEdge::in, tracktion::AudioFadeCurve::concave).wasOk()
                && session.setGainCurve(first, { { 0.5, -6.0 }, { 1.5, 0.0 } }).wasOk(), "D146 the first part");
        require(session.reverseAudioParts({ second }).wasOk() && session.resizePart(second, 3.3).wasOk() && session.stretchParts({ second }, 0.9, false).wasOk(), "D146 the second part");
        const auto roomPart = partsOn(session, room).front().identity;

        const auto plan = session.stemPlan({ first, second, roomPart });
        require(plan.refusal.isEmpty() && plan.sources.size() == 3, ("D146 a plan: " + plan.refusal).toRawUTF8());
        const Choice choice { true, false, true, false, false, false };
        std::unique_ptr<stems::Job> job;
        const auto made = separate(session, plan.sources, choice, job);
        const auto before = session.trackNames();
        const auto filesBefore = AudioEditingChecks::filesIn(session.mediaRoot().getChildFile("Audio"));
        juce::StringArray skipped;
        const auto added = session.addStems(plan.sources, choice, made, skipped);
        require(added.wasOk() && skipped.isEmpty(), added.getErrorMessage().toRawUTF8());

        const auto names = session.trackNames();
        const auto at = names.indexOf("Suno");
        require(names[at + 1] == "Suno Vocals" && names[at + 2] == "Suno Bass" && names[at + 3] == "Suno Rest", "D146 the stem tracks in order, directly below");
        const auto roomAt = names.indexOf("Room");
        require(names[roomAt + 1] == "Room Vocals" && names[roomAt + 2] == "Room Bass" && names[roomAt + 3] == "Room Rest"
                && names.size() == before.size() + 6, "D146 another track has a set of its own");
        std::vector<std::vector<juce::ValueTree>> sets(3); // the new parts of each source
        for (int i = 1; i <= 3; ++i)
        {
            const auto track = session.trackIdentity(at + i);
            require(session.trackColour(track) == colour && std::abs(session.trackGainDb(track) + 3.0) < 0.01 && std::abs(session.trackPan(track) - 0.25) < 0.01
                    && session.trackFolder(track) == session.trackFolder(song) && session.trackOutputDestination(track) == bus,
                    "D146 colour, fader, pan, folder and output are the original's");
            const auto on = partsOn(session, track);
            require(on.size() == 2, "D146 the parts of one track share its stem tracks");
            for (size_t p = 0; p < 2; ++p)
            {
                const auto got = *session.audioPart(on[p].identity), want = *session.audioPart(p == 0 ? first : second);
                require(std::abs(got.startSeconds - want.startSeconds) < 1.0e-6 && std::abs(got.lengthSeconds - want.lengthSeconds) < 1.0e-6
                        && std::abs(got.stretch - want.stretch) < 1.0e-9 && got.reversed == want.reversed && std::abs(got.gainDb - want.gainDb) < 1.0e-3
                        && std::abs(got.fadeInSeconds - want.fadeInSeconds) < 1.0e-6 && std::abs(got.fadeOutSeconds - want.fadeOutSeconds) < 1.0e-6
                        && got.fadeInShape == want.fadeInShape && !session.partMuted(on[p].identity), "D146 a new part repeats the original's");
                require(got.offsetSeconds < 1.0 / 40000 && got.reference.startsWith("Audio/"), "D146 its file holds only what the part plays");
                sets[p].push_back(on[p].identity);
            }
            const auto curve = session.gainLanePoints(on[0].identity, true), drawn = session.gainLanePoints(first, true);
            require(curve.size() == drawn.size() && !curve.empty() && std::abs(curve.back().beat - drawn.back().beat) < 1.0e-4
                    && std::abs(curve.back().value - drawn.back().value) < 1.0e-6, "D146 the gain curve is at the same moments");
            sets[2].push_back(partsOn(session, session.trackIdentity(roomAt + i)).front().identity);
        }
        requireSameSound(session, first, sets[0]);
        requireSameSound(session, second, sets[1]);
        requireSameSound(session, roomPart, sets[2]);
        require(read(session.audioPart(sets[2].front())->file).getNumChannels() == 1, "D146 a mono file has mono stems");
        require(session.partMuted(first) && session.partMuted(second) && session.partMuted(roomPart) && !session.partMuted(third) && !session.trackMuted(song),
                "D146 the separated parts are muted, not their track nor the other parts");
        require(session.selectedArrangementParts().size() == 9, "D146 the new parts are selected");
        require(session.undoDescription() == "Separate Stems" && session.undo() && session.trackNames() == before && !session.partMuted(first)
                && session.redo() && session.trackNames() == names && session.partMuted(first), "D146 one undo step");
        require(!session.audioPart(partsOn(session, session.trackIdentity(at + 1)).front().identity)->missing, "D146 redo finds the files");
        require(std::abs(session.trackGainDb(session.trackIdentity(at + 1)) + 3.0) < 0.01, "D146 redo keeps the fader");
        require(AudioEditingChecks::filesIn(session.mediaRoot().getChildFile("Audio")) == filesBefore + 9, "D146 one file per part and stem");
        require(session.undo(), "D146 undo again");
        job.reset();

        // The document moved on: one part deleted, one changed, one only moved.
        {
            const auto again = session.stemPlan({ first, third, roomPart });
            const auto files = separate(session, again.sources, choice, job);
            require(session.deleteParts({ third }).wasOk() && session.trimPartStart(first, 1.0).wasOk() && session.selectParts({ roomPart })
                    && session.moveParts({ roomPart }, 0, 2.0).wasOk(), "D146 the document changes");
            const auto count = session.trackNames().size();
            skipped.clear();
            require(session.addStems(again.sources, choice, files, skipped).wasOk() && skipped.size() == 2 && session.trackNames().size() == count + 3
                    && !session.partMuted(first), "D146 nothing is added for a deleted or changed part");
            require(std::abs(partsOn(session, session.trackIdentity(session.trackNames().indexOf("Room") + 1)).front().start - 2.0) < 1.0e-6,
                    "D146 a moved part's stems are where it is now");
            require(session.undo(), "D146 undo");
            job.reset();
        }

        // Warped: from the copy it plays, without markers.
        {
            const auto markers = std::vector<audioQuantise::Marker> { { 1.0, 1.2, audioQuantise::MarkerKind::guided }, { 3.0, 2.9, audioQuantise::MarkerKind::guided } };
            require(session.setWarpMarkers(roomPart, markers, "Warp").wasOk(), "D146 a warped part");
            require(session.stemPlan({ roomPart }).refusal.contains("being prepared"), "D146 not before its copy is ready");
            for (int i = 0; i < 2000 && session.audioPart(roomPart)->warpPending; ++i) UI::pump(10);
            const auto warped = session.stemPlan({ roomPart });
            require(warped.refusal.isEmpty() && warped.sources.front().region.file == session.audioPart(roomPart)->file, warped.refusal.toRawUTF8());
            const auto files = separate(session, warped.sources, all, job);
            skipped.clear();
            require(session.addStems(warped.sources, all, files, skipped).wasOk() && skipped.isEmpty(), "D146 a warped part is separated");
            std::vector<juce::ValueTree> set;
            for (int i = 1; i <= 6; ++i)
            {
                set.push_back(partsOn(session, session.trackIdentity(session.trackNames().indexOf("Room") + i)).front().identity);
                require(!session.isWarped(set.back()) && std::abs(session.audioPart(set.back())->lengthSeconds - session.audioPart(roomPart)->lengthSeconds) < 1.0e-6,
                        "D146 its stems carry no markers");
            }
            requireSameSound(session, roomPart, set);
            require(session.undo(), "D146 undo");
            job.reset();
        }

        // Crossfading parts stay so when both are separated; otherwise the fade is the part's own.
        {
            const auto song2 = import(session, "Cross", directory.getChildFile("Suno mix.wav"));
            require(session.splitParts({ partsOn(session, song2).front().identity }, { 6.0 }, false).wasOk(), "D146 two parts");
            auto pair = partsOn(session, song2);
            require(session.crossfadeAudioParts({ pair[0].identity, pair[1].identity }).wasOk(), "D146 a crossfade");
            const auto fade = session.audioPart(pair[0].identity)->fadeOutSeconds;
            for (const bool both : { true, false })
            {
                const auto crossed = session.stemPlan(both ? std::vector { pair[0].identity, pair[1].identity } : std::vector { pair[0].identity });
                const auto files = separate(session, crossed.sources, choice, job);
                skipped.clear();
                require(session.addStems(crossed.sources, choice, files, skipped).wasOk(), "D146 crossfading parts");
                const auto stem = *session.audioPart(partsOn(session, session.trackIdentity(session.trackNames().indexOf("Cross") + 1)).front().identity);
                require(fade > 0.01 && std::abs(stem.fadeOutSeconds - fade) < 1.0e-6 && (stem.overlapOutSeconds > 0) == both, "D146 the crossfade is kept");
                require(session.undo(), "D146 undo");
                job.reset();
            }
        }

        // What cannot be separated says why.
        const auto refusal = [&](const std::vector<juce::ValueTree>& which) { return session.stemPlan(which).refusal; };
        require(refusal({}).contains("Select an audio part"), "D146 nothing selected");
        require(session.setTracksDisabled({ room }, {}, true).wasOk() && refusal({ roomPart }).contains("disabled track") && session.undo(), "D146 a disabled track");
        require(session.freezeTracks({ room }).wasOk() && refusal({ roomPart }).contains("frozen track") && session.undo(), "D146 a frozen track");
        {
            const auto silence = directory.getChildFile("Hour.wav");
            silence.deleteFile();
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> stream(silence.createOutputStream().release());
            auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(8000).withNumChannels(1).withBitsPerSample(8));
            juce::AudioBuffer<float> quiet(1, 8000 * 3610);
            quiet.clear();
            require(writer != nullptr && writer->writeFromAudioSampleBuffer(quiet, 0, quiet.getNumSamples()), "D146 an hour of silence");
            writer.reset();
            const auto hour = import(session, "Hour", silence);
            require(refusal({ partsOn(session, hour).front().identity }).contains("more than an hour"), "D146 more than an hour");
        }
        require(session.audioPart(first)->file.deleteFile(), "D146 delete the file");
        juce::Thread::sleep(510);
        require(refusal({ first }).contains("missing"), "D146 a missing file");
    }

    static void checkViews(const juce::File& directory)
    {
        style::LookAndFeel look;
        StemPanel panel(all);
        require(panel.summary() == "6 new tracks. Together they sound like the original.", "D146 the summary of six stems");
        for (const auto stem : { Stem::guitar, Stem::piano, Stem::other }) panel.box(stem).setToggleState(false, juce::sendNotificationSync);
        require(panel.summary() == "4 new tracks: 3 stems and Rest, with Guitar, Piano and Other in one track. Together they sound like the original.", panel.summary().toRawUTF8());
        for (const auto stem : { Stem::vocals, Stem::drums, Stem::bass }) panel.box(stem).setToggleState(false, juce::sendNotificationSync);
        require(panel.summary() == "Choose at least one stem.", "D146 none chosen");

        ProjectSession session(directory.getChildFile("StemViews"));
        require(session.newComposition().wasOk(), "D146 views");
        const auto track = import(session, "Suno", AudioEditingChecks::writeWave(directory.getChildFile("Suno mix.wav"), 44100, 2, 12.0));
        StemStrip strip(session);
        strip.setLookAndFeel(&look);
        strip.setSize(900, 40);
        juce::String notice, detail;
        strip.onNotice = [&](juce::String heading, juce::String message) { notice = heading; detail = message; };
        const auto part = partsOn(session, track).front().identity;
        // D147: the light crosses the whole strip, under the text, while the job works.
        const auto checkLight = [&](StemStrip& working)
        {
            auto& light = working.backgroundLight();
            require(light.running() && !light.phase(), "D147 the light runs with the job, and no snapshot shows it");
            if (style::motion::reduceMotion()) return;
            const auto still = working.createComponentSnapshot(working.getLocalBounds(), true, 1.0f);
            style::motion::setEnabled(true);
            light.updateAt(1000.0);
            light.updateAt(2200.0);
            const auto lit = working.createComponentSnapshot(working.getLocalBounds(), true, 1.0f);
            transcriptionChecks::snapshot(working, "stem-strip-light");
            style::motion::setEnabled(false);
            light.updateAt(2300.0);
            const auto differs = [&](int x, int y) { return still.getPixelAt(x, y) != lit.getPixelAt(x, y); };
            require(differs(450, 6) && differs(450, 34) && !differs(20, 6) && !differs(880, 34) && !light.phase(),
                    "D147 half way, the light is in the middle of the strip, above and below the bar");
        };
        const auto run = [&](bool cancel, bool fail, const std::function<void()>& meanwhile = {})
        {
            notice.clear();
            const auto sources = session.stemPlan({ part }).sources;
            auto engine = std::make_unique<FakeEngine>();
            engine->fail = fail;
            const auto folder = session.stemWorkFolder();
            auto shown = std::make_shared<juce::WaitableEvent>(), go = std::make_shared<juce::WaitableEvent>();
            engine->onWindow = [shown, go, n = engine->windows] { if (*n == 2) { shown->signal(); go->wait(5000); } };
            strip.start(std::make_unique<stems::Job>(std::move(engine), std::vector { sources.front().region }, all, folder, juce::int64(1) << 40), sources);
            require(strip.running() && strip.isVisible(), "D146 the strip shows while running");
            if (!fail) { require(shown->wait(20000), "D146 the second window"); transcriptionChecks::snapshot(strip, "stem-strip"); checkLight(strip); }
            if (meanwhile) meanwhile();
            if (cancel) strip.cancel();
            go->signal();
            for (int i = 0; i < 4000 && strip.running(); ++i) { juce::Thread::sleep(2); strip.poll(); }
            require(!strip.running() && !strip.isVisible() && !folder.exists(), "D146 the strip and the job's folder go away");
            require(!strip.backgroundLight().running(), "D147 the light ends with the job");
        };
        const auto tracks = session.trackNames();
        run(true, false);
        require(session.trackNames() == tracks && notice.isEmpty() && !session.partMuted(part), "D146 cancel changes nothing, silently");
        run(false, true);
        require(session.trackNames() == tracks && notice == "Stems not separated" && detail == "engine failure Nothing was changed.", detail.toRawUTF8());
        run(false, false, [&] { require(session.trimPartStart(part, 1.0).wasOk(), "D146 a change meanwhile"); });
        require(session.trackNames() == tracks && detail.contains("Suno mix") && detail.contains("deleted or changed"), "D146 a changed part is named");
        run(false, false);
        require(session.trackNames().size() == tracks.size() + 6 && notice.isEmpty() && session.partMuted(part), "D146 the stems join the project");
        // An untitled project saved while the job runs: its media moves, the stems follow.
        require(session.undo(), "D146 undo");
        run(false, false, [&] { require(session.save(directory.getChildFile("Saved.composer")).wasOk(), "D146 save meanwhile"); });
        require(session.trackNames().size() == tracks.size() + 6 && notice.isEmpty()
                && session.audioPart(session.selectedArrangementParts().front())->file.isAChildOf(directory.getChildFile("Saved.composer")), "D146 into the saved package");
        strip.setLookAndFeel(nullptr);
    }

    static void checkWindow(const juce::File& directory)
    {
        MainComponent main(directory.getChildFile("StemWindow"));
        main.setSize(1400, 900);
        auto& session = main.session;
        require(session.newComposition().wasOk(), "D146 UI: fixture");
        require(main.commands.find(command::separateStems) != nullptr && !main.commands.search("separate stems").empty()
                && main.commands.shortcut(command::separateStems).isEmpty(), "D146 UI: registered, found by search, no default key");
        require(!main.commands.enabled(command::separateStems) && !main.commands.enabled(command::cancelTranscription), "D146 UI: unavailable without an audio part");
        const auto track = import(session, "Suno", AudioEditingChecks::writeWave(directory.getChildFile("Suno mix.wav"), 44100, 2, 12.0));
        main.refresh();
        require(main.commands.enabled(command::separateStems), "D146 UI: available with an audio part");
        require(session.setTracksDisabled({ track }, {}, true).wasOk(), "D146 UI: disable");
        main.commands.invoke(command::separateStems);
        require(!main.stemDialog, "D146 UI: a refusal opens no dialog");
        require(session.undo(), "D146 UI: enable");
        session.applicationSettings().removeValue("stemChoice");
        main.commands.invoke(command::separateStems);
        UI::pump(300);
        require(static_cast<bool>(main.stemDialog), "D146 UI: the dialog opens");
        auto* dialog = main.stemDialog.get();
        auto* panel = dynamic_cast<StemPanel*>(dialog->options().content.get());
        require(panel != nullptr && panel->choice() == all, "D146 UI: every stem the first time");
        transcriptionChecks::snapshot(main, "stem-window");
        const auto shot = [&](const juce::String& name)
        {
            const auto folder = juce::SystemStats::getEnvironmentVariable("CLEF_SNAPSHOTS", {});
            if (folder.isNotEmpty()) UI::write(main.createComponentSnapshot(dialog->box().expanded(20), true, 2.0f), juce::File(folder).getChildFile(name + ".png"));
        };
        shot("stem-dialog");
        for (int i = 0; i < stems::stemCount; ++i) panel->box(static_cast<Stem>(i)).setToggleState(false, juce::sendNotificationSync);
        require(!dialog->button(1)->isEnabled() && dialog->keyPressed(juce::KeyPress(juce::KeyPress::returnKey)) && dialog->isOpen(),
                "D146 UI: with no stem Separate is disabled, Return included");
        panel->box(Stem::vocals).setToggleState(true, juce::sendNotificationSync);
        panel->box(Stem::drums).setToggleState(true, juce::sendNotificationSync);
        panel->box(Stem::bass).setToggleState(true, juce::sendNotificationSync);
        require(dialog->button(1)->isEnabled(), "D146 UI: Separate comes back");
        shot("stem-dialog-rest");
        require(dialog->answer(1), "D146 UI: Separate");
        UI::pump(50);
        require(main.stemStrip->running() && !main.commands.enabled(command::separateStems) && !main.commands.enabled(command::transcribeToMidi)
                && main.commands.enabled(command::cancelTranscription), "D146 UI: one audio job at a time");
        main.commands.invoke(command::cancelTranscription);
        for (int i = 0; i < 6000 && main.stemStrip->running(); ++i) UI::pump(10);
        require(!main.stemStrip->running(), "D146 UI: Cancel serves the separation");
        main.commands.invoke(command::separateStems);
        panel = main.stemDialog.get() != nullptr ? dynamic_cast<StemPanel*>(main.stemDialog.get()->options().content.get()) : nullptr;
        require(panel != nullptr && stems::toText(panel->choice()) == "111000", "D146 UI: the last choice is remembered");
        main.stemDialog.reset();
    }

    static void run(const juce::File& directory)
    {
        directory.createDirectory();
        checkChoice();
        checkJob(directory);
        checkDocument(directory);
        checkViews(directory);
        checkWindow(directory);
    }

    // The real network through the job, against Demucs 4.1.0 in Python on the same 12 seconds.
    static int runWeights(const juce::File& directory)
    {
        if (!stems::demucsModelFolder().getChildFile("htdemucs_6s.onnx").existsAsFile())
        {
            std::cout << "SKIP: Demucs's network is not in " << stems::demucsModelFolder().getFullPathName() << " (CLEF_DEMUCS_MODELS)\n";
            return 77;
        }
        directory.createDirectory();
        constexpr int n = 12 * demucs::sampleRate;
        const auto signal = demucs::parity::signal(n);
        juce::AudioBuffer<float> audio(2, n);
        for (int c = 0; c < 2; ++c) audio.copyFrom(c, 0, signal.data() + c * n, n);
        const auto file = directory.getChildFile("signal.wav");
        {
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> stream(file.createOutputStream().release());
            auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(demucs::sampleRate).withNumChannels(2)
                .withBitsPerSample(32).withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
            require(writer != nullptr && writer->writeFromAudioSampleBuffer(audio, 0, n), "D146 the signal is written");
        }
        const auto started = juce::Time::getMillisecondCounterHiRes();
        stems::Job job(stems::makeDemucsBackend(), { { file, 0, 12, 1, false } }, all, directory.getChildFile("Work"), juce::int64(1) << 40);
        for (int i = 0; i < 30000 && !job.done(); ++i) juce::Thread::sleep(10);
        require(job.done() && job.outcome().wasOk(), job.done() ? job.outcome().getErrorMessage().toRawUTF8() : "D146 the network finishes");
        const auto fixture = demucs::parity::read(CLEF_SOURCE_ROOT "/Tests/Fixtures/demucs-parity.bin");
        const auto& want = fixture.at("network").values;
        const auto each = want.size() / demucs::sourceCount;
        const size_t sources[] { demucs::vocals, demucs::drums, demucs::bass, demucs::guitar, demucs::piano };
        const auto& files = job.results().front().files;
        for (size_t i = 0; i < 5; ++i)
        {
            const auto stem = read(files[i]);
            std::vector<float> got;
            for (int c = 0; c < 2; ++c) for (int s = 0; s < n; s += 211) got.push_back(stem.getSample(c, s));
            const auto error = demucs::parity::errorDb(got, { want.begin() + static_cast<std::ptrdiff_t>(sources[i] * each), want.begin() + static_cast<std::ptrdiff_t>((sources[i] + 1) * each) });
            std::cout << "D146 " << stems::nameOf(static_cast<Stem>(i)) << ": error " << juce::String(error, 1) << " dB\n";
            require(error < -50, "D146 a stem is Demucs's own");
        }
        require(peakError(sum(files), audio) < -90, "D146 the real stems add up to the original");
        std::cout << "D146 12 s separated in " << juce::roundToInt(juce::Time::getMillisecondCounterHiRes() - started) << " ms, engine start included\n";
        // A song of one's own: its stems are kept in CLEF_STEMS_OUT and the time is measured.
        const juce::File song(juce::SystemStats::getEnvironmentVariable("CLEF_STEMS_AUDIO", {}));
        const juce::File kept(juce::SystemStats::getEnvironmentVariable("CLEF_STEMS_OUT", {}));
        if (song.existsAsFile() && kept.isDirectory())
        {
            const auto original = read(song);
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            const std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(song));
            const auto seconds = original.getNumSamples() / reader->sampleRate, from = juce::Time::getMillisecondCounterHiRes();
            stems::Job real(stems::makeDemucsBackend(), { { song, 0, seconds, 1, false } }, all, directory.getChildFile("Song"), juce::int64(1) << 40);
            while (!real.done()) juce::Thread::sleep(10);
            require(real.outcome().wasOk(), real.outcome().getErrorMessage().toRawUTF8());
            std::cout << "D146 " << juce::roundToInt(seconds) << " s of music in " << juce::roundToInt(juce::Time::getMillisecondCounterHiRes() - from)
                      << " ms; the stems' sum is " << juce::String(peakError(sum(real.results().front().files), original), 1) << " dBFS off\n";
            for (const auto& file : real.results().front().files) file.moveFileTo(kept.getChildFile(file.getFileName().substring(2)));
        }
        return 0;
    }
};
}
