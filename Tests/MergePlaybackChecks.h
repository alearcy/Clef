#pragma once
// D127 part 1: two mono audio tracks become one stereo track. Included after BouncePlaybackChecks.h, whose helpers
// it reuses.

namespace
{
// A mono float file of one constant value, so each side of a merged file is recognised sample by sample.
juce::File writeMonoLevel(const juce::File& file, double rate, double seconds, float level)
{
    juce::AudioBuffer<float> audio(1, static_cast<int>(rate * seconds));
    juce::FloatVectorOperations::fill(audio.getWritePointer(0), level, audio.getNumSamples());
    std::unique_ptr<juce::OutputStream> stream(file.createOutputStream().release());
    auto writer = juce::WavAudioFormat().createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(rate).withNumChannels(1)
        .withBitsPerSample(32).withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    check(writer != nullptr && writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples()), "D127 level written");
    return file;
}
float mergedSample(const juce::File& file, int channel, double seconds)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    check(reader != nullptr && reader->numChannels == 2, "D127 a stereo file");
    juce::AudioBuffer<float> buffer(2, 1);
    reader->read(&buffer, 0, 1, static_cast<juce::int64>(seconds * reader->sampleRate), true, true);
    return buffer.getSample(channel, 0);
}
}

void checkMergePlayback()
{
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("D127Merge-" + juce::Uuid().toString());
    folder.createDirectory();
    composer::ProjectSession session(folder.getChildFile("Settings"));
    auto& engine = *te::Engine::getEngines()[0];
    const auto device = engine.getDeviceManager().getSampleRate();
    const double rate = device > 0 ? device : 48000.0;

    const auto audioTrack = [&](const juce::String& file, float level, double seconds)
    {
        check(session.addAudioTrack().wasOk(), "D127 an audio track");
        const auto track = session.selectedTrackIdentity();
        check(session.importAudio({ writeMonoLevel(folder.getChildFile(file), rate, seconds, level) }, track, 0).wasOk(), "D127 import");
        finishImport(session);
        return track;
    };
    const auto upper = audioTrack("left.wav", 0.25f, 1.0);
    const auto lower = audioTrack("right.wav", -0.5f, 2.0);
    const auto before = composer::channelTracks(freezeEdit()).size();

    check(session.mergePlan({ upper }).refusal.isNotEmpty(), "D127 one track is refused");
    const auto plan = session.mergePlan({ lower, upper });
    check(plan.refusal.isEmpty() && plan.upper == upper && !plan.aligned, "D127 arrangement order, parts of different lengths warn");

    check(session.mergeMonoTracks({ upper, lower }, false).wasOk(), "D127 merge");
    const auto merged = session.selectedTrackIdentity();
    check(composer::channelTracks(freezeEdit()).size() == before + 1 && session.trackMuted(upper) && session.trackMuted(lower)
          && !session.trackMuted(merged), "D127 a new track, the sources muted");
    const auto fileOfMerged = [&]
    {
        auto* track = dynamic_cast<te::AudioTrack*>(te::findTrackForState(freezeEdit(), session.selectedTrackIdentity()));
        check(track != nullptr && track->getClips().size() == 1, "D127 one merged part");
        return session.audioPart(track->getClips()[0]->state)->file;
    };
    auto file = fileOfMerged();
    check(std::abs(mergedSample(file, 0, 0.5) - 0.25f) < 1.0e-4f && std::abs(mergedSample(file, 1, 0.5) + 0.5f) < 1.0e-4f, "D127 upper is L, lower is R");
    check(std::abs(mergedSample(file, 0, 1.5)) < 1.0e-6f && std::abs(mergedSample(file, 1, 1.5) + 0.5f) < 1.0e-4f, "D127 silence where one side has nothing");

    check(session.undo() && composer::channelTracks(freezeEdit()).size() == before && !session.trackMuted(upper) && !session.trackMuted(lower),
          "D127 one undo step");
    check(session.mergeMonoTracks({ upper, lower }, true).wasOk(), "D127 merge swapped");
    file = fileOfMerged();
    check(std::abs(mergedSample(file, 0, 0.5) + 0.5f) < 1.0e-4f && std::abs(mergedSample(file, 1, 0.5) - 0.25f) < 1.0e-4f, "D127 Swap L / R");
    folder.deleteRecursively();
}
