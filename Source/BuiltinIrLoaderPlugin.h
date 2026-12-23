#pragma once
#include <tracktion_engine/tracktion_engine.h>
#include <juce_dsp/juce_dsp.h>
#include "BuiltinEqDsp.h"
#include "BuiltinFx.h"
#include <atomic>
#include <optional>

// D141: Clef IR Loader, convolution with an external impulse response.
//
// The impulse response is copied into the project: the plugin state carries it as FLAC (24-bit, base64),
// so it never breaks when the original file moves, and it travels with presets, copies and undo. The message
// thread prepares the response and leaves it in `pending`; whoever runs the engines takes it from there, because
// JUCE's convolution accepts a response from one thread at a time. While playing that is the audio thread: JUCE's
// zero-latency convolution (uniform partitions) resamples it to the session rate in its own background thread and
// swaps it in with a crossfade, so the audio thread never allocates. initialise() instead waits for the engines to
// hold it, so playback and renders start with the whole response. A 4-channel file is true stereo (LL, LR, RL, RR)
// and runs two engines.
//
// Wet path: pre-delay, convolution, low cut, high cut (12 dB/oct, matched biquads), output gain; then mix
// with the dry signal, which needs no delay because the convolution has no latency. Length trims the
// response's tail (the trimmed copy is reloaded a moment after the knob stops).
namespace composer::builtinFx
{
class IrLoaderPlugin final : public tracktion::Plugin, private juce::Timer
{
public:
    static constexpr double maximumSeconds = 10.0, maximumPreDelayMs = 250.0;
    // A synced pre-delay follows the tempo; the delay line holds up to this much (a half note at 60 BPM).
    static constexpr double maximumDelayMs = 2000.0;
    static constexpr int overviewPoints = 512;
    // Synced pre-delay values: note names and their length in quarter notes, shortest first.
    static constexpr std::array<const char*, 13> noteNames { "1/64", "1/32T", "1/32", "1/16T", "1/16", "1/8T", "1/16D",
                                                            "1/8", "1/4T", "1/8D", "1/4", "1/4D", "1/2" };
    static constexpr std::array<double, 13> noteBeats { 1.0 / 16.0, 1.0 / 12.0, 1.0 / 8.0, 1.0 / 6.0, 1.0 / 4.0, 1.0 / 3.0, 3.0 / 8.0,
                                                       1.0 / 2.0, 2.0 / 3.0, 3.0 / 4.0, 1.0, 1.5, 2.0 };
    static constexpr int defaultNote = 4; // 1/16

    explicit IrLoaderPlugin(tracktion::PluginCreationInfo info) : Plugin(info)
    {
        auto* um = getUndoManager();
        const auto db = text::db;
        const auto ms = text::ms;
        const auto hz = text::hz;
        const auto number = text::number;
        const auto onOff = [](float v) { return v >= 0.5f ? juce::String("On") : juce::String("Off"); };
        const auto toggle = [](const juce::String& s) { return s.trim().equalsIgnoreCase("on") || s.getFloatValue() >= 0.5f ? 1.0f : 0.0f; };
        const auto noteText = [](float v) { return juce::String(noteNames[static_cast<size_t>(noteIndex(v))]); };
        const auto noteParse = [](const juce::String& s)
        {
            for (size_t i = 0; i < noteNames.size(); ++i)
                if (s.trim().equalsIgnoreCase(noteNames[i])) return static_cast<float>(i);
            return static_cast<float>(defaultNote);
        };
        juce::NormalisableRange<float> lowRange { 20.0f, 2000.0f };
        lowRange.setSkewForCentre(200.0f);
        juce::NormalisableRange<float> highRange { 1000.0f, 20000.0f };
        highRange.setSkewForCentre(6000.0f);
        juce::NormalisableRange<float> preRange { 0.0f, static_cast<float>(maximumPreDelayMs) };
        preRange.setSkewForCentre(30.0f);
        juce::NormalisableRange<float> lengthRange { 0.05f, static_cast<float>(maximumSeconds) };
        lengthRange.setSkewForCentre(2.0f);

        mix.referTo(state, "mix", um, 0.3f);
        preDelay.referTo(state, "preDelay", um, 0.0f);
        preDelaySync.referTo(state, "preDelaySync", um, 0.0f);
        preDelayNote.referTo(state, "preDelayNote", um, static_cast<float>(defaultNote));
        lowCut.referTo(state, "lowCut", um, 20.0f);
        highCut.referTo(state, "highCut", um, 20000.0f);
        gain.referTo(state, "gain", um, 0.0f);
        length.referTo(state, "length", um, static_cast<float>(maximumSeconds));
        pMix = addParam("mix", "Mix", { 0.0f, 1.0f }, text::percent, [](const juce::String& s) { return s.getFloatValue() / 100.0f; });
        pPreDelay = addParam("preDelay", "Pre-delay", preRange, ms, number);
        pPreDelaySync = addParam("preDelaySync", "Pre-delay Sync", { 0.0f, 1.0f, 1.0f }, onOff, toggle);
        pPreDelayNote = addParam("preDelayNote", "Pre-delay Note", { 0.0f, static_cast<float>(noteNames.size() - 1), 1.0f }, noteText, noteParse);
        pLowCut = addParam("lowCut", "Low Cut", lowRange, [hz](float v) { return v <= 20.5f ? juce::String("Off") : hz(v); }, number);
        pHighCut = addParam("highCut", "High Cut", highRange, [hz](float v) { return v >= 19900.0f ? juce::String("Off") : hz(v); }, number);
        pGain = addParam("gain", "Gain", { -24.0f, 24.0f }, db, number);
        pLength = addParam("length", "Length", lengthRange, text::seconds,
                           [](const juce::String& s) { return s.getFloatValue() * (s.containsIgnoreCase("ms") ? 0.001f : 1.0f); });
        for (auto [p, v] : { std::pair { pMix, &mix }, { pPreDelay, &preDelay }, { pPreDelaySync, &preDelaySync }, { pPreDelayNote, &preDelayNote },
                             { pLowCut, &lowCut }, { pHighCut, &highCut }, { pGain, &gain }, { pLength, &length } })
            p->attachToCurrentValue(*v);
        decodeStoredResponse();
        queueResponse();
        startTimer(150); // also reads the tempo (readTempo) for a synced pre-delay
    }

    ~IrLoaderPlugin() override
    {
        stopTimer();
        notifyListenersOfDeletion();
        for (auto* p : { pMix.get(), pPreDelay.get(), pPreDelaySync.get(), pPreDelayNote.get(), pLowCut.get(), pHighCut.get(), pGain.get(), pLength.get() })
            p->detachFromCurrentValue();
    }

    static const char* getPluginName() { return "Clef IR Loader"; }
    static constexpr const char* xmlTypeName = irLoaderType;
    juce::String getName() const override { return getPluginName(); }
    juce::String getPluginType() override { return irLoaderType; }
    juce::String getShortName(int) override { return "IR"; }
    juce::String getSelectableDescription() override { return getPluginName(); }
    bool canBeAddedToClip() override { return false; }
    bool canBeAddedToRack() override { return true; }
    bool takesMidiInput() override { return false; }
    bool producesAudioWhenNoAudioInput() override { return false; }
    bool noTail() override { return false; }
    double getTailLength() const override { return responseSeconds.load(std::memory_order_relaxed) + maximumDelayMs * 0.001; }
    BusLayout getBusses() const override { return BusLayout::singleStereoInOut(); }
    int getNumOutputChannelsGivenInputs(int) override { return 2; }

    tracktion::AutomatableParameter::Ptr pMix, pPreDelay, pPreDelaySync, pPreDelayNote, pLowCut, pHighCut, pGain, pLength;

    static int noteIndex(float v) { return juce::jlimit(0, static_cast<int>(noteNames.size()) - 1, juce::roundToInt(v)); }
    bool preDelaySynced() const { return pPreDelaySync->getCurrentValue() >= 0.5f; }
    // The pre-delay in use, in milliseconds: the knob's time, or the note at the tempo under the playhead.
    double preDelayMs() const
    {
        if (!preDelaySynced()) return pPreDelay->getCurrentValue();
        const auto beats = noteBeats[static_cast<size_t>(noteIndex(pPreDelayNote->getCurrentValue()))];
        return std::min(maximumDelayMs, beats * 60000.0 / std::max(1.0, bpm.load(std::memory_order_relaxed)));
    }

    // ---- Message thread -------------------------------------------------------------------------------
    // Reads an audio file and makes it this plugin's response, copied into the project. One undo step.
    juce::Result loadFile(const juce::File& file)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
        if (reader == nullptr) return juce::Result::fail("Clef IR Loader cannot read " + file.getFileName() + ".");
        if (reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0) return juce::Result::fail(file.getFileName() + " is empty.");
        const auto frames = static_cast<int>(std::min<juce::int64>(reader->lengthInSamples, static_cast<juce::int64>(reader->sampleRate * maximumSeconds)));
        const int channels = reader->numChannels >= 4 ? 4 : juce::jlimit(1, 2, static_cast<int>(reader->numChannels));
        juce::AudioBuffer<float> audio(channels, frames);
        reader->read(&audio, 0, frames, 0, true, channels > 1);
        juce::MemoryBlock encoded;
        if (!encode(audio, reader->sampleRate, encoded)) return juce::Result::fail("The impulse response could not be stored.");
        getUndoManager()->beginNewTransaction("Load impulse response");
        state.setProperty(irNameID, file.getFileNameWithoutExtension(), getUndoManager());
        state.setProperty(irDataID, encoded.toBase64Encoding(), getUndoManager());
        state.setProperty(irFolderFileID, file.getFullPathName(), nullptr);
        // The property listener decodes and loads it.
        return juce::Result::ok();
    }

    juce::String responseName() const { return state[irNameID].toString(); }
    bool hasResponse() const { return response.getNumSamples() > 0; }
    int responseChannels() const { return response.getNumChannels(); }
    double responseLengthSeconds() const { return responseRate > 0.0 ? response.getNumSamples() / responseRate : 0.0; }
    // Peak overview of the whole stored response, channels summed: overviewPoints values 0..1.
    const std::array<float, overviewPoints>& overview() const { return peaks; }
    // The file the response came from (for stepping through its folder); may no longer exist.
    juce::File sourceFile() const { return juce::File(state[irFolderFileID].toString()); }

    // ---- Audio ----------------------------------------------------------------------------------------
    void initialise(const tracktion::PluginInitialisationInfo& info) override
    {
        rate = info.sampleRate;
        const auto block = static_cast<juce::uint32>(juce::jmax(512, info.blockSizeSamples));
        maximumBlock = static_cast<int>(block);
        juce::dsp::ProcessSpec spec { info.sampleRate, block, 2 };
        if (std::abs(pLength->getCurrentValue() - queuedLength) > 1e-4f) queueResponse(); // moved since the timer last looked
        {
            const juce::SpinLock::ScopedLockType lock(pendingLock);
            takePending();
        }
        // prepare() runs the engines' queued loads and builds them here, before the first block: an engine swapped in
        // later has no history, and a render would lose the tail of everything played until then.
        left.prepare(spec);
        right.prepare(spec);
        wet.setSize(4, maximumBlock, false, true, false);
        const auto delayLength = static_cast<int>(std::ceil(maximumDelayMs * 0.001 * info.sampleRate)) + 1;
        delay.setSize(2, delayLength, false, true, false);
        delayWrite = 0;
        for (auto& s : filters) s.reset();
    }
    void deinitialise() override {}
    void reset() override
    {
        left.reset();
        right.reset();
        delay.clear();
        for (auto& s : filters) s.reset();
    }

    void applyToBuffer(const tracktion::PluginRenderContext& fc) override
    {
        auto* buffer = fc.destBuffer;
        if (buffer == nullptr || fc.bufferNumSamples <= 0) return;
        if (buffer->getNumChannels() < 2) return; // the graph gives a stereo buffer (two outputs)
        if (const juce::SpinLock::ScopedTryLockType lock(pendingLock); lock.isLocked()) takePending();
        if (!loaded.load(std::memory_order_acquire)) return; // no response yet: pass the signal through
        const auto mixAmount = juce::jlimit(0.0f, 1.0f, pMix->getCurrentValue());
        const auto wetGain = juce::Decibels::decibelsToGain(pGain->getCurrentValue());
        const int delaySamples = juce::jlimit(0, delay.getNumSamples() - 1, juce::roundToInt(preDelayMs() * 0.001 * rate));
        updateFilters();
        const bool trueStereo = engineChannels.load(std::memory_order_relaxed) == 4;
        for (int done = 0; done < fc.bufferNumSamples;)
        {
            const int num = juce::jmin(maximumBlock, fc.bufferNumSamples - done);
            const int start = fc.bufferStartSample + done;
            // Pre-delay into the wet buffer.
            for (int ch = 0; ch < 2; ++ch)
            {
                const auto* in = buffer->getReadPointer(ch, start);
                auto* line = delay.getWritePointer(ch);
                auto* out = wet.getWritePointer(ch);
                int w = delayWrite;
                const int size = delay.getNumSamples();
                for (int i = 0; i < num; ++i)
                {
                    line[w] = in[i];
                    int r = w - delaySamples;
                    if (r < 0) r += size;
                    out[i] = line[r];
                    if (++w == size) w = 0;
                }
            }
            delayWrite = (delayWrite + num) % delay.getNumSamples();
            if (trueStereo)
            {
                // L feeds (LL, LR) in channels 2-3, R feeds (RL, RR) in channels 0-1; then L = LL + RL, R = LR + RR.
                wet.copyFrom(2, 0, wet, 0, 0, num);
                wet.copyFrom(3, 0, wet, 0, 0, num);
                wet.copyFrom(0, 0, wet, 1, 0, num);
                float* fromLeft[] { wet.getWritePointer(2), wet.getWritePointer(3) };
                float* fromRight[] { wet.getWritePointer(0), wet.getWritePointer(1) };
                juce::dsp::AudioBlock<float> a(fromLeft, 2, static_cast<size_t>(num)), b(fromRight, 2, static_cast<size_t>(num));
                left.process(juce::dsp::ProcessContextReplacing<float>(a));
                right.process(juce::dsp::ProcessContextReplacing<float>(b));
                wet.addFrom(0, 0, wet, 2, 0, num);
                wet.addFrom(1, 0, wet, 3, 0, num);
            }
            else
            {
                float* channels[] { wet.getWritePointer(0), wet.getWritePointer(1) };
                juce::dsp::AudioBlock<float> block(channels, 2, static_cast<size_t>(num));
                left.process(juce::dsp::ProcessContextReplacing<float>(block));
            }
            for (int ch = 0; ch < 2; ++ch)
            {
                auto* w = wet.getWritePointer(ch);
                auto* io = buffer->getWritePointer(ch, start);
                auto& low = filters[static_cast<size_t>(ch)];
                auto& high = filters[static_cast<size_t>(ch + 2)];
                for (int i = 0; i < num; ++i)
                {
                    double y = w[i];
                    if (lowOn) y = low.process(lowCoefficients, y);
                    if (highOn) y = high.process(highCoefficients, y);
                    io[i] = static_cast<float>(io[i] * (1.0f - mixAmount) + static_cast<float>(y) * wetGain * mixAmount);
                }
            }
            done += num;
        }
    }

    void restorePluginStateFromValueTree(const juce::ValueTree& v) override
    {
        tracktion::copyPropertiesToCachedValues(v, mix, preDelay, preDelaySync, preDelayNote, lowCut, highCut, gain, length);
        for (const auto& id : { irNameID, irDataID, irFolderFileID })
            if (v.hasProperty(id)) state.setProperty(id, v[id], nullptr);
    }

    std::unique_ptr<EditorComponent> createEditor() override;

protected:
    void valueTreePropertyChanged(juce::ValueTree& tree, const juce::Identifier& id) override
    {
        Plugin::valueTreePropertyChanged(tree, id);
        if (tree == state && id == irDataID) { decodeStoredResponse(); queueResponse(); }
    }

private:
    inline static const juce::Identifier irNameID { "irName" }, irDataID { "irData" }, irFolderFileID { "irSource" };

    static bool encode(const juce::AudioBuffer<float>& audio, double sampleRate, juce::MemoryBlock& out)
    {
        juce::FlacAudioFormat flac;
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream>(out, false);
        auto writer = flac.createWriterFor(stream, juce::AudioFormatWriterOptions {}.withSampleRate(sampleRate)
                                                       .withNumChannels(audio.getNumChannels()).withBitsPerSample(24));
        if (writer == nullptr) return false;
        const bool written = writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples());
        writer.reset(); // flushes the stream into `out`
        return written;
    }

    // Message thread: the stored FLAC back into `response`, and the waveform overview.
    void decodeStoredResponse()
    {
        response.setSize(0, 0);
        responseRate = 0.0;
        peaks.fill(0.0f);
        juce::MemoryBlock data;
        if (!data.fromBase64Encoding(state[irDataID].toString()) || data.getSize() == 0) { responseSeconds.store(0.0); return; }
        juce::FlacAudioFormat flac;
        std::unique_ptr<juce::AudioFormatReader> reader(flac.createReaderFor(new juce::MemoryInputStream(data, false), true));
        if (reader == nullptr || reader->lengthInSamples <= 0) return;
        response.setSize(static_cast<int>(reader->numChannels), static_cast<int>(reader->lengthInSamples));
        reader->read(&response, 0, response.getNumSamples(), 0, true, true);
        responseRate = reader->sampleRate;
        responseSeconds.store(responseLengthSeconds(), std::memory_order_relaxed);
        const int n = response.getNumSamples();
        for (int p = 0; p < overviewPoints; ++p)
        {
            const int from = static_cast<int>(static_cast<juce::int64>(n) * p / overviewPoints);
            const int to = juce::jmax(from + 1, static_cast<int>(static_cast<juce::int64>(n) * (p + 1) / overviewPoints));
            float peak = 0.0f;
            for (int ch = 0; ch < response.getNumChannels(); ++ch)
                peak = juce::jmax(peak, response.getMagnitude(ch, from, juce::jmin(to, n) - from));
            peaks[static_cast<size_t>(p)] = peak;
        }
        const auto top = *std::max_element(peaks.begin(), peaks.end());
        if (top > 0.0f) for (auto& v : peaks) v /= top;
    }

    // Message thread: the response trimmed to Length, ready for the engines.
    void queueResponse()
    {
        queuedLength = pLength->getCurrentValue();
        if (response.getNumSamples() == 0 || responseRate <= 0.0)
        {
            const juce::SpinLock::ScopedLockType lock(pendingLock);
            pending.reset();
            loaded.store(false, std::memory_order_release);
            return;
        }
        const int frames = juce::jlimit(1, response.getNumSamples(), static_cast<int>(queuedLength * responseRate));
        const auto take = [&](int a, int b)
        {
            juce::AudioBuffer<float> part(2, frames);
            part.copyFrom(0, 0, response, juce::jmin(a, response.getNumChannels() - 1), 0, frames);
            part.copyFrom(1, 0, response, juce::jmin(b, response.getNumChannels() - 1), 0, frames);
            // A short fade at the cut keeps a trimmed tail from clicking.
            const int fade = juce::jmin(frames, static_cast<int>(responseRate * 0.01));
            if (frames < response.getNumSamples()) part.applyGainRamp(frames - fade, fade, 1.0f, 0.0f);
            return part;
        };
        Pending next { take(0, 1), {}, responseRate };
        if (response.getNumChannels() >= 4) next.right = take(2, 3);
        const juce::SpinLock::ScopedLockType lock(pendingLock);
        pending = std::move(next); // the audio thread only tries this lock: it never waits for the swap
    }

    // Under pendingLock, on the thread that runs the engines: moves only, so it neither allocates nor frees.
    void takePending()
    {
        if (!pending) return;
        using C = juce::dsp::Convolution;
        const bool trueStereo = pending->right.getNumSamples() > 0;
        left.loadImpulseResponse(std::move(pending->left), pending->rate, C::Stereo::yes, C::Trim::no, C::Normalise::yes);
        if (trueStereo) right.loadImpulseResponse(std::move(pending->right), pending->rate, C::Stereo::yes, C::Trim::no, C::Normalise::yes);
        engineChannels.store(trueStereo ? 4 : 2, std::memory_order_relaxed);
        pending.reset();
        loaded.store(true, std::memory_order_release);
    }

    // The tempo under the playhead, read on the message thread for the audio thread's synced pre-delay.
    void readTempo()
    {
        const auto now = edit.tempoSequence.getTempoAt(edit.getTransport().getPosition()).getBpm();
        if (now > 0.0) bpm.store(now, std::memory_order_relaxed);
    }

    void timerCallback() override
    {
        readTempo();
        // Length: reload once the value has rested (a drag or automation would otherwise reload constantly).
        const auto now = pLength->getCurrentValue();
        if (std::abs(now - queuedLength) < 1e-4f) { pendingLength = now; return; }
        if (std::abs(now - pendingLength) > 1e-4f) { pendingLength = now; return; }
        queueResponse();
    }

    void updateFilters()
    {
        const auto low = pLowCut->getCurrentValue(), high = pHighCut->getCurrentValue();
        lowOn = low > 20.5f;
        highOn = high < 19900.0f;
        if (lowOn && std::abs(low - designedLow) > 0.01f)
        {
            designedLow = low;
            lowCoefficients = eq::matched({ 0.0, 0.0, 1.0, 1.0, 1.0 / 0.7071, 1.0 }, 2.0 * eq::pi * low / rate);
        }
        if (highOn && std::abs(high - designedHigh) > 0.01f)
        {
            designedHigh = high;
            highCoefficients = eq::matched({ 1.0, 0.0, 0.0, 1.0, 1.0 / 0.7071, 1.0 }, 2.0 * eq::pi * std::min<double>(high, 0.45 * rate) / rate);
        }
    }

    juce::CachedValue<float> mix, preDelay, preDelaySync, preDelayNote, lowCut, highCut, gain, length;
    std::atomic<double> bpm { 120.0 };
    juce::dsp::Convolution left, right;
    juce::AudioBuffer<float> response, wet, delay;
    double responseRate = 0.0, rate = 48000.0;
    std::atomic<double> responseSeconds { 0.0 };
    std::array<float, overviewPoints> peaks {};
    std::atomic<bool> loaded { false };
    std::atomic<int> engineChannels { 2 };
    struct Pending { juce::AudioBuffer<float> left, right; double rate = 0.0; }; // right: true stereo only
    std::optional<Pending> pending;
    juce::SpinLock pendingLock;
    float queuedLength = -1.0f, pendingLength = -1.0f;
    int maximumBlock = 512, delayWrite = 0;
    std::array<eq::Section, 4> filters {};
    eq::Biquad lowCoefficients {}, highCoefficients {};
    float designedLow = -1.0f, designedHigh = -1.0f;
    bool lowOn = false, highOn = false;
};
}
