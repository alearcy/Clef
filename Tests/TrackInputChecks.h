#pragma once
// D127 part 2: tracks as an audio input, through the hosted software device. Sources hold constant values, so a
// recorded sample says which sources reached the input and at what level. Included after MergePlaybackChecks.h.

void checkTrackInputPlayback()
{
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("D127Input-" + juce::Uuid().toString());
    folder.createDirectory();
    composer::ProjectSession session(folder.getChildFile("Settings"));
    auto& engine = *te::Engine::getEngines()[0];
    auto& io = engine.getDeviceManager().getHostedAudioDeviceInterface();
    te::HostedAudioDeviceInterface::Parameters params;
    params.inputChannels = 2; params.outputChannels = 2;
    params.sampleRate = 48000; params.blockSize = 128;
    io.initialise(params); io.prepareToPlay(params.sampleRate, params.blockSize);
    check(session.initialisePlayback().wasOk(), "D127 software device");
    check(session.setCountIn(composer::ProjectSession::CountIn::off).wasOk(), "D127 no count-in");
    juce::AudioBuffer<float> buffer(2, params.blockSize);
    juce::MidiBuffer noMidi;
    const auto run = [&](double seconds)
    {
        float peak = 0;
        for (int b = 0; b < static_cast<int>(seconds * params.sampleRate / params.blockSize); ++b)
        {
            buffer.clear();
            io.processBlock(buffer, noMidi);
            peak = std::max(peak, buffer.getMagnitude(0, 0, buffer.getNumSamples()));
            if (b % 64 == 0) juce::MessageManager::getInstance()->runDispatchLoopUntil(1);
        }
        return peak;
    };
    const auto audioTrack = [&] { check(session.addAudioTrack().wasOk(), "D127 an audio track"); return session.selectedTrackIdentity(); };
    const auto sourceTrack = [&](const juce::String& file, float level)
    {
        const auto track = audioTrack();
        check(session.importAudio({ writeMonoLevel(folder.getChildFile(file), 48000, 4.0, level) }, track, 0).wasOk(), "D127 import");
        finishImport(session);
        return track;
    };
    const auto first = sourceTrack("first.wav", 0.25f), second = sourceTrack("second.wav", 0.125f);
    const auto receiver = audioTrack();

    check(session.setTrackInputSource(receiver, first, true).wasOk() && session.setTrackInputSource(receiver, second, true).wasOk()
          && session.trackInputCount(receiver) == 2 && session.audioInputName(receiver) == "2 tracks" && !session.audioMonitoring(receiver),
          "D127 two sources, Post, not monitored");
    check(!session.setTrackInputSource(first, receiver, true).wasOk(), "D127 a loop is refused");
    check(!session.trackNames().joinIntoString(",").contains("Input "), "D127 the summing bus is not a channel");

    const auto record = [&]
    {
        check(session.toggleRecordArm(receiver).wasOk(), "D127 arm");
        check(session.seek(0).wasOk(), "D127 to the start");
        const auto started = session.record();
        check(started.wasOk(), ("D127 record: " + started.getErrorMessage()).toRawUTF8());
        run(1.0);
        session.stop();
        check(session.toggleRecordArm(receiver).wasOk(), "D127 disarm");
        auto* track = dynamic_cast<te::AudioTrack*>(te::findTrackForState(freezeEdit(), receiver));
        check(track != nullptr && !track->getClips().isEmpty(), "D127 a part was recorded");
        auto* wave = dynamic_cast<te::WaveAudioClip*>(track->getClips().getLast());
        const auto file = session.audioPart(wave->state)->file;
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
        juce::AudioBuffer<float> samples(2, 1);
        reader->read(&samples, 0, 1, static_cast<juce::int64>(0.5 * reader->sampleRate), true, true);
        check(session.deleteParts({ wave->state }).wasOk(), "D127 clean the receiver");
        return samples.getSample(0, 0);
    };
    const auto heard = record();
    check(std::abs(heard - 0.375f) < 1.0e-3f, ("D127 the recorded input is the sum of the sources: " + juce::String(heard)).toRawUTF8());

    check(session.setTrackState({ first }, false, true).wasOk(), "D127 mute a source");
    check(std::abs(record() - 0.375f) < 1.0e-3f, "D127 a muted source still feeds");
    check(session.setTrackState({ first }, false, false).wasOk() && session.setTrackInputSource(receiver, second, true, false, false).wasOk(), "D127 one off");
    check(std::abs(record() - 0.25f) < 1.0e-3f, "D127 an off source does not feed");
    check(session.setTrackInputSource(receiver, second, true).wasOk(), "D127 on again");
    check(session.undo() && !session.trackInputSources(receiver)[2].enabled && session.redo() && session.trackInputSources(receiver)[2].enabled,
          "D127 on and off are undo steps");

    // The bus itself is never heard: only monitoring lets muted sources reach the outputs.
    check(session.setTrackState({ first, second }, false, true).wasOk() && session.seek(0).wasOk(), "D127 both muted");
    session.play();
    run(0.3);
    const auto quiet = run(0.3);
    check(quiet < 1.0e-4f, ("D127 unmonitored: silent: " + juce::String(quiet)).toRawUTF8());
    session.stop();
    check(session.setAudioMonitoring(true, receiver).wasOk() && session.seek(0).wasOk(), "D127 monitor the sources");
    session.play();
    run(0.3);
    const auto monitored = run(0.3);
    check(std::abs(monitored - 0.375f) < 1.0e-2f, ("D127 monitored: the sum is heard once: " + juce::String(monitored)).toRawUTF8());
    session.stop();
    check(session.setAudioMonitoring(false, receiver).wasOk() && session.setTrackState({ first, second }, false, false).wasOk(), "D127 restore");
    check(session.setTrackState({ receiver }, true, true).wasOk() && std::abs(record() - 0.375f) < 1.0e-3f, "D127 a soloed receiver still records");
    check(session.setTrackState({ receiver }, true, false).wasOk(), "D127 solo off");

    const auto package = folder.getChildFile("Inputs.clef");
    check(session.save(package).wasOk() && session.open(package).wasOk(), "D127 save and reopen");
    const auto reopened = session.trackIdentity(3), source = session.trackIdentity(1);
    check(session.trackInputCount(reopened) == 2, "D127 the links reopen");
    const auto before = session.parts().size();
    check(session.toggleRecordArm(reopened).wasOk() && session.seek(0).wasOk() && session.record().wasOk(), "D127 record after reopening");
    run(0.5);
    session.stop();
    check(session.toggleRecordArm(reopened).wasOk(), "D127 disarm");
    check(session.parts().size() == before + 1, ("D127 the take after reopening: " + juce::String((int) before) + " then " + juce::String((int) session.parts().size())).toRawUTF8());
    check(session.deleteTracks({ source }).wasOk() && session.trackInputCount(reopened) == 1, "D127 deleting a source removes its link");
    check(session.undo() && session.trackInputCount(session.trackIdentity(3)) == 2, "D127 and undo restores it");
    check(session.clearTrackInputSources(session.trackIdentity(3)).wasOk() && session.trackInputCount(session.trackIdentity(3)) == 0
          && session.audioInputName(session.trackIdentity(3)) == "None", "D127 clear");
    folder.deleteRecursively();
}
