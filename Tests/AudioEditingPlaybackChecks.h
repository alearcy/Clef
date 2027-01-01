#pragma once
// D05: rendered audio parts. A split plays sample-identically to the unsplit part; a 44.1 kHz file in a 48 kHz
// render keeps its timing and length; an imported reference plays in sync with a MIDI part; a tempo change
// moves the MIDI part and leaves the audio part where it was. Included after TrackKindPlaybackChecks.h,
// whose impulse fixtures and render helper it reuses.

namespace
{
// As NodeRenderContext does before each block: a file still being opened is asked for again. Inside the player a track asks
// its parts once per block, so a file that was not open at that moment would make the render wait for ever.
void waitForSources(te::graph::Node& root, juce::Range<int64_t> range)
{
    const auto until = juce::Time::getMillisecondCounterHiRes() + 60000;
    const auto nodes = te::graph::getNodes(root, te::graph::VertexOrdering::postordering);
    for (;;)
    {
        bool ready = true;
        for (auto* node : nodes)
        {
            node->prepareForNextBlock(range);
            ready = ready && (!node->getDirectInputNodes().empty() || node->isReadyToProcess());
        }
        if (ready) return;
        check(juce::Time::getMillisecondCounterHiRes() < until, "D05 the files of the render open");
        juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
    }
}

juce::AudioBuffer<float> renderBuffer(te::Edit& edit, double rate, int block, double seconds)
{
    edit.dispatchPendingUpdatesSynchronously();
    te::graph::PlayHead playHead;
    te::graph::PlayHeadState state {playHead};
    te::ProcessState process {state, edit.tempoSequence};
    te::CreateNodeParams params {process}; params.sampleRate = rate; params.blockSize = block;
    params.forRendering = true;
    te::graph::NodePlayer player;
    player.setNode(te::createNodeForEdit(edit, params), rate, block);
    check(player.getNode() != nullptr, "D05 edit graph allocated");
    playHead.playSyncedToRange({});
    const auto total = static_cast<int>(rate * seconds);
    juce::AudioBuffer<float> result(2, total + block);
    result.clear();
    choc::buffer::ChannelArrayBuffer<float> audio(2, static_cast<choc::buffer::FrameCount>(block));
    te::MidiMessageArray midi;
    for (int64_t position = 0; position < total; position += block)
    {
        audio.clear(); midi.clear();
        juce::Range<int64_t> range(position, position + block);
        playHead.setReferenceSampleRange(range);
        process.update(rate, range, te::ProcessState::UpdateContinuityFlags::yes);
        waitForSources(*player.getNode(), range);
        player.process({static_cast<choc::buffer::FrameCount>(block), range, {audio, midi}});
        auto buffer = te::graph::toAudioBuffer(audio.getView());
        for (int c = 0; c < 2; ++c) result.copyFrom(c, static_cast<int>(position), buffer, c, 0, block);
    }
    result.setSize(2, total, true);
    return result;
}

juce::File writeNoiseWave(const juce::File& file, double rate, double seconds)
{
    file.deleteFile();
    juce::AudioBuffer<float> audio(2, static_cast<int>(rate * seconds));
    juce::Random random(5);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < audio.getNumSamples(); ++i) audio.setSample(c, i, (random.nextFloat() * 2.0f - 1.0f) * 0.5f);
    juce::WavAudioFormat format;
    std::unique_ptr<juce::OutputStream> stream(file.createOutputStream().release());
    auto writer = format.createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(rate).withNumChannels(2)
        .withBitsPerSample(32).withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    check(writer != nullptr && writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples()), "D05 noise wave written");
    return file;
}

void finishImport(composer::ProjectSession& session)
{
    const auto until = juce::Time::getMillisecondCounterHiRes() + 20000;
    while (juce::Time::getMillisecondCounterHiRes() < until)
    {
        if (const auto report = session.updateAudioImport())
        {
            check(report->imported >= 1, "D05 the import adds its part");
            return;
        }
        juce::Thread::sleep(2);
    }
    check(false, "D05 the import finishes");
}
}

void checkAudioEditingPlayback()
{
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("D05Playback-" + juce::Uuid().toString());
    folder.createDirectory();
    const double rate = 48000;
    {
        // ---- A split plays sample-identically to the whole part ----
        composer::ProjectSession session(folder.getChildFile("Split"));
        auto& edit = *te::Engine::getEngines()[0]->getActiveEdits().getEdits()[0];
        check(session.addAudioTrack().wasOk(), "D05 an audio track");
        const auto track = session.selectedTrackIdentity();
        check(session.importAudio({ writeNoiseWave(folder.getChildFile("noise.wav"), rate, 2.0) }, track, 0).wasOk(), "D05 import noise");
        finishImport(session);
        const auto whole = renderBuffer(edit, rate, 512, 2.0);
        juce::ValueTree part;
        for (const auto& p : session.parts()) if (p.audio) part = p.identity;
        check(session.splitParts({ part }, { 1.37 }, false).wasOk(), "D05 split off the grid");
        const auto pieces = renderBuffer(edit, rate, 512, 2.0);
        float worst = 0, loudest = 0;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < whole.getNumSamples(); ++i)
            {
                worst = std::max(worst, std::abs(whole.getSample(c, i) - pieces.getSample(c, i)));
                loudest = std::max(loudest, std::abs(whole.getSample(c, i)));
            }
        check(loudest > 0.1f, "D05 the part sounds");
        check(worst < 1.0e-6f, ("D05 the split pieces play sample-identically to the whole part (worst " + juce::String(worst) + ")").toRawUTF8());
        // D05 refinement: the waveform zoom is a drawing scale; the render does not change at ×16.
        session.setWaveformZoom(composer::ProjectSession::maxWaveformZoom);
        const auto zoomed = renderBuffer(edit, rate, 512, 2.0);
        float zoomDifference = 0;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < pieces.getNumSamples(); ++i) zoomDifference = std::max(zoomDifference, std::abs(pieces.getSample(c, i) - zoomed.getSample(c, i)));
        check(zoomDifference == 0.0f, "D05 the waveform zoom leaves the rendered audio sample-identical");
        session.setWaveformZoom(composer::ProjectSession::minWaveformZoom);
        // Left trim keeps the remaining audio in place.
        check(session.trimPartStart(part, 0.5).wasOk(), "D05 trim the first piece");
        const auto trimmed = renderBuffer(edit, rate, 512, 2.0);
        const auto from = static_cast<int>(session.secondsAtBeat(0.5) * rate) + 64;
        float moved = 0;
        for (int c = 0; c < 2; ++c)
            for (int i = from; i < whole.getNumSamples(); ++i) moved = std::max(moved, std::abs(whole.getSample(c, i) - trimmed.getSample(c, i)));
        check(moved < 1.0e-6f, "D05 a left trim leaves the rest of the audio exactly where it was");
    }
    {
        // ---- A 44.1 kHz file in a 48 kHz render: the right time and length ----
        composer::ProjectSession session(folder.getChildFile("Rate"));
        auto& edit = *te::Engine::getEngines()[0]->getActiveEdits().getEdits()[0];
        check(session.addAudioTrack().wasOk(), "D05 an audio track for the rate case");
        const auto wave = writeImpulseWave(folder.getChildFile("impulse441.wav"), 44100, 0.5, 0.5f, 1.0);
        check(session.importAudio({ wave }, session.selectedTrackIdentity(), 0).wasOk(), "D05 import a 44.1 kHz file");
        finishImport(session);
        juce::ValueTree part;
        for (const auto& p : session.parts()) if (p.audio) part = p.identity;
        check(std::abs(session.audioPart(part)->lengthSeconds - 1.0) < 1.0e-6, "D05 the part is as long as the file in seconds");
        // The converted impulse is band-limited (E11: linear-phase sinc), so it rings on both sides: its position is its largest sample.
        const auto peaks = renderPeaks(edit, rate, 512, 1.2);
        const auto loudest = std::max_element(peaks.begin(), peaks.end(), [](const auto& a, const auto& b) { return a.level < b.level; });
        check(!peaks.empty() && std::abs(loudest->at - static_cast<int64_t>(rate * 0.5)) <= 2,
              ("D05 the 44.1 kHz impulse plays at 0.5 s in a 48 kHz render (sample " + juce::String(peaks.empty() ? -1 : loudest->at) + ")").toRawUTF8());
    }
    {
        // ---- A file named as a loop ("… 78bpm", whole bars) is no loop: it plays at its own time, untouched ----
        composer::ProjectSession session(folder.getChildFile("Loop"));
        auto& edit = *te::Engine::getEngines()[0]->getActiveEdits().getEdits()[0];
        check(session.addAudioTrack().wasOk(), "D05 an audio track for the loop");
        const auto wave = writeImpulseWave(folder.getChildFile("Loop_78bpm.wav"), rate, 2.0, 0.5f, 4 * 60.0 / 78.0);
        check(session.importAudio({ wave }, session.selectedTrackIdentity(), 0).wasOk(), "D05 import the loop");
        finishImport(session);
        const auto checkLoop = [&](te::Edit& edit, const char* when)
        {
            const auto played = renderBuffer(edit, rate, 512, 3.0);
            int heard = 0, loudest = 0;
            for (int i = 0; i < played.getNumSamples(); ++i)
            {
                if (std::abs(played.getSample(0, i)) > 0.01f) ++heard;
                if (std::abs(played.getSample(0, i)) > std::abs(played.getSample(0, loudest))) loudest = i;
            }
            check(heard == 1 && loudest == static_cast<int>(rate * 2.0), ("D05 the loop's attack plays once, at sample 96000, " + juce::String(when)
                  + " (" + juce::String(heard) + " samples heard, the loudest at " + juce::String(loudest) + ")").toRawUTF8());
        };
        check(session.setTempoPoints({ { 0, 78 } }, "Change tempo").wasOk(), "D05 the loop's own tempo");
        checkLoop(edit, "at its own tempo");
        check(session.setTempoPoints({ { 0, 60 } }, "Change tempo").wasOk(), "D05 another tempo");
        checkLoop(edit, "at another tempo");
        // A project saved while the part still followed the tempo and key is put right when it opens.
        for (auto* clip : te::getAudioTracks(edit)[1]->getClips())
            clip->state.setProperty(te::IDs::autoTempo, true, nullptr).setProperty(te::IDs::autoPitch, true, nullptr);
        const auto saved = folder.getChildFile("Loop.clefproject");
        check(session.save(saved).wasOk() && session.open(saved).wasOk(), "D05 save and reopen the loop");
        auto& reopened = *te::Engine::getEngines()[0]->getActiveEdits().getEdits().getLast();
        auto* part = te::getAudioTracks(reopened)[1]->getClips().getFirst();
        check(part && !static_cast<bool>(part->state[te::IDs::autoTempo]) && !static_cast<bool>(part->state[te::IDs::autoPitch]),
              "D05 a reopened part no longer follows the tempo or key");
        checkLoop(reopened, "in a project saved before the fix");
    }
    {
        // ---- In sync with a MIDI part; a tempo change moves the MIDI part, never the audio part ----
        composer::ProjectSession session(folder.getChildFile("Sync"));
        auto& engine = *te::Engine::getEngines()[0];
        auto& edit = *engine.getActiveEdits().getEdits()[0];
        engine.getPluginManager().createPluginInstance = [](const juce::PluginDescription&, double, int, juce::String&)
            -> std::unique_ptr<juce::AudioPluginInstance> { return std::make_unique<LatentImpulseInstrument>(0); };
        juce::PluginDescription synth;
        LatentImpulseInstrument().fillInPluginDescription(synth);
        check(session.loadInstrument(synth).wasOk(), "D05 an instrument on the MIDI track");
        std::vector<juce::ValueTree> added;
        check(session.addNotes({{2, 0.25, 60, 100}}, added).wasOk(), "D05 a MIDI note on beat 2");
        check(session.addAudioTrack().wasOk(), "D05 the reference track");
        const auto noteSeconds = session.secondsAtBeat(2.0);
        const auto wave = writeImpulseWave(folder.getChildFile("reference.wav"), rate, 0.25, 0.5f, 2.0);
        check(session.importAudio({ wave }, session.selectedTrackIdentity(), 0).wasOk(), "D05 import the reference");
        finishImport(session);
        auto peaks = renderPeaks(edit, rate, 512, 2.2);
        check(peaks.size() == 2 && peaks[0].at == static_cast<int64_t>(rate * 0.25)
              && peaks[1].at == static_cast<int64_t>(std::llround(noteSeconds * rate)),
              "D05 the reference plays in sync with the MIDI part");
        check(session.setTempoPoints({ { 0, 60 } }, "Change tempo").wasOk(), "D05 halve the tempo");
        peaks = renderPeaks(edit, rate, 512, 4.4);
        check(peaks.size() == 2 && peaks[0].at == static_cast<int64_t>(rate * 0.25)
              && peaks[1].at == static_cast<int64_t>(std::llround(session.secondsAtBeat(2.0) * rate)) && std::abs(session.secondsAtBeat(2.0) - 2.0 * noteSeconds) < 1.0e-9,
              "D05 after a tempo change the MIDI note moves with its beat; the audio stays at its time");
        engine.getPluginManager().createPluginInstance = {};
    }
    folder.deleteRecursively();
    std::cout << "D05 audio parts render PASS: split sample-identical, left trim in place, 44.1 kHz in 48 kHz, MIDI sync, time lock\n";
}

