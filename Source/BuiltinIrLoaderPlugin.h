#pragma once
#include <tracktion_engine/tracktion_engine.h>
#include "BuiltinEqDsp.h"
#include "BuiltinFx.h"
#include "PartitionedConvolver.h"
#include <atomic>
#include <memory>
#include <mutex>

// D141: Clef IR Loader, convolution with an external impulse response.
//
// The impulse response is copied into the project: the plugin state carries it as FLAC (24-bit, base64),
// so it never breaks when the original file moves, and it travels with presets, copies and undo. The message
// thread trims the response to Length; a background thread brings it to the session's rate and builds the engine
// (PartitionedConvolver); the audio thread takes the finished engine with a try-lock, crossfades to it and hands the
// old one back to be freed, so it never waits, allocates or frees. initialise() builds the engine itself when it is
// not there yet, so playback and renders start with the whole response. A 4-channel file is true stereo
// (LL, LR, RL, RR).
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
        {
            const std::lock_guard<std::mutex> lock(shared->mutex);
            ++shared->generation; // an engine still being built is not wanted
        }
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
        maximumBlock = juce::jmax(512, info.blockSizeSamples);
        if (std::abs(pLength->getCurrentValue() - queuedLength) > 1e-4f) queueResponse(); // moved since the timer last looked
        prepareEngine();
        wet.setSize(4, maximumBlock, false, true, false);
        const auto delayLength = static_cast<int>(std::ceil(maximumDelayMs * 0.001 * info.sampleRate)) + 1;
        delay.setSize(2, delayLength, false, true, false);
        delayWrite = 0;
        for (auto& s : filters) s.reset();
    }
    void deinitialise() override {}
    void reset() override
    {
        if (current) current->convolver.reset();
        if (previous) previous->convolver.reset();
        delay.clear();
        for (auto& s : filters) s.reset();
    }

    void applyToBuffer(const tracktion::PluginRenderContext& fc) override
    {
        auto* buffer = fc.destBuffer;
        if (buffer == nullptr || fc.bufferNumSamples <= 0) return;
        if (buffer->getNumChannels() < 2) return; // the graph gives a stereo buffer (two outputs)
        exchangeEngines();
        if (current == nullptr) return; // no response yet: pass the signal through
        const auto mixAmount = juce::jlimit(0.0f, 1.0f, pMix->getCurrentValue());
        const auto wetGain = juce::Decibels::decibelsToGain(pGain->getCurrentValue());
        const int delaySamples = juce::jlimit(0, delay.getNumSamples() - 1, juce::roundToInt(preDelayMs() * 0.001 * rate));
        updateFilters();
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
            if (fadeLeft > 0) for (int ch = 0; ch < 2; ++ch) wet.copyFrom(ch + 2, 0, wet, ch, 0, num);
            float* now[] { wet.getWritePointer(0), wet.getWritePointer(1) };
            current->convolver.process(now, num);
            if (fadeLeft > 0)
            {
                // From the response before; from the plain signal when there was none.
                float* before[] { wet.getWritePointer(2), wet.getWritePointer(3) };
                if (previous) previous->convolver.process(before, num);
                for (int i = 0; i < num; ++i)
                {
                    fadeLeft = juce::jmax(0, fadeLeft - 1);
                    const auto old = static_cast<float>(fadeLeft) / static_cast<float>(fadeLength);
                    for (int ch = 0; ch < 2; ++ch) now[ch][i] += (before[ch][i] - now[ch][i]) * old;
                }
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

    // `response` (LL RR, or LL LR RL RR) at `sessionRate`, each input's pair of channels brought to the same energy.
    static juce::AudioBuffer<float> prepared(const juce::AudioBuffer<float>& response, double responseRate, double sessionRate)
    {
        juce::AudioBuffer<float> result(response);
        if (!juce::approximatelyEqual(responseRate, sessionRate))
        {
            juce::MemoryAudioSource memory(result, false);
            juce::ResamplingAudioSource resampler(&memory, false, result.getNumChannels());
            const auto ratio = responseRate / sessionRate;
            juce::AudioBuffer<float> resampled(result.getNumChannels(), juce::roundToInt(juce::jmax(1.0, result.getNumSamples() / ratio)));
            resampler.setResamplingRatio(ratio);
            resampler.prepareToPlay(resampled.getNumSamples(), responseRate);
            resampler.getNextAudioBlock({ &resampled, 0, resampled.getNumSamples() });
            result = std::move(resampled);
        }
        for (int pair = 0; pair < result.getNumChannels(); pair += 2)
        {
            double energy = 0.0;
            for (int ch = pair; ch < pair + 2; ++ch)
            {
                double sum = 0.0;
                for (int i = 0; i < result.getNumSamples(); ++i) sum += static_cast<double>(result.getSample(ch, i)) * result.getSample(ch, i);
                energy = juce::jmax(energy, sum);
            }
            if (energy < 1e-8) continue;
            for (int ch = pair; ch < pair + 2; ++ch) result.applyGain(ch, 0, result.getNumSamples(), static_cast<float>(0.125 / std::sqrt(energy)));
        }
        return result;
    }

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

    // The response trimmed to Length, two or four channels, at its own rate.
    struct Source { juce::AudioBuffer<float> audio; double rate = 0.0; };
    struct Convolver { PartitionedConvolver convolver; int generation = 0; };
    // What the plugin and the building thread share: a build may outlive the plugin.
    struct Shared
    {
        std::mutex mutex; // never on the audio thread
        std::shared_ptr<const Source> source;
        double sessionRate = 0.0;
        int generation = 0; // grows when the source or the rate changes
        int built = -1; // the generation already handed over, or in place
        juce::SpinLock handover; // held to move pointers only; the audio thread only tries it
        std::unique_ptr<Convolver> ready, retired;
        std::atomic<bool> wanted { false }; // there is a response to play
    };
    struct Builder { juce::ThreadPool pool { juce::ThreadPoolOptions {}.withThreadName("Clef IR").withNumberOfThreads(1) }; };

    static std::unique_ptr<Convolver> build(const Source& source, double sessionRate, int generation)
    {
        return std::unique_ptr<Convolver>(new Convolver { PartitionedConvolver(prepared(source.audio, source.rate, sessionRate)), generation });
    }

    // Message thread (or initialise): the response trimmed to Length, to be built in the background.
    void queueResponse()
    {
        queuedLength = pLength->getCurrentValue();
        std::shared_ptr<Source> next;
        if (response.getNumSamples() > 0 && responseRate > 0.0)
        {
            const int channels = response.getNumChannels() >= 4 ? 4 : 2;
            const int frames = juce::jlimit(1, response.getNumSamples(), static_cast<int>(queuedLength * responseRate));
            next = std::make_shared<Source>();
            next->rate = responseRate;
            next->audio.setSize(channels, frames);
            for (int ch = 0; ch < channels; ++ch) next->audio.copyFrom(ch, 0, response, juce::jmin(ch, response.getNumChannels() - 1), 0, frames);
            // A short fade at the cut keeps a trimmed tail from clicking.
            const int fade = juce::jmin(frames, static_cast<int>(responseRate * 0.01));
            if (frames < response.getNumSamples()) next->audio.applyGainRamp(frames - fade, fade, 1.0f, 0.0f);
        }
        std::unique_ptr<Convolver> outdated;
        const std::lock_guard<std::mutex> lock(shared->mutex);
        shared->source = next;
        ++shared->generation;
        {
            const juce::SpinLock::ScopedLockType hold(shared->handover);
            outdated = std::move(shared->ready);
            shared->wanted.store(next != nullptr, std::memory_order_release);
        }
        if (next == nullptr || shared->sessionRate <= 0.0) return; // initialise() builds the first one
        builder->pool.addJob([state = shared]
        {
            std::shared_ptr<const Source> source;
            double sessionRate = 0.0;
            int generation = 0;
            {
                const std::lock_guard<std::mutex> hold(state->mutex);
                source = state->source;
                sessionRate = state->sessionRate;
                generation = state->generation;
                if (source == nullptr || state->built == generation) return;
            }
            auto built = build(*source, sessionRate, generation);
            const std::lock_guard<std::mutex> hold(state->mutex);
            if (state->generation != generation || state->built == generation) return; // a newer one is on its way, or initialise() built it
            state->built = generation;
            const juce::SpinLock::ScopedLockType move(state->handover);
            std::swap(state->ready, built); // what it replaces is freed here, after the locks
        });
    }

    // initialise(), while no block is processed: the engine for this response and rate is in place, with no history.
    void prepareEngine()
    {
        std::shared_ptr<const Source> source;
        std::unique_ptr<Convolver> ready, retired;
        int generation = 0;
        {
            const std::lock_guard<std::mutex> lock(shared->mutex);
            if (!juce::approximatelyEqual(shared->sessionRate, rate)) { shared->sessionRate = rate; ++shared->generation; }
            source = shared->source;
            generation = shared->built = shared->generation; // a build under way is not needed
            const juce::SpinLock::ScopedLockType hold(shared->handover);
            ready = std::move(shared->ready);
            retired = std::move(shared->retired);
        }
        previous.reset();
        fadeLeft = 0;
        fadeLength = juce::jmax(1, juce::roundToInt(rate * 0.05));
        if (source == nullptr) current.reset();
        else if (ready && ready->generation == generation) current = std::move(ready);
        else if (current && current->generation == generation) current->convolver.reset();
        else current = build(*source, rate, generation);
    }

    // Audio thread: hands back what it no longer plays and takes a new engine, moving pointers only.
    void exchangeEngines() noexcept
    {
        const juce::SpinLock::ScopedTryLockType lock(shared->handover);
        if (!lock.isLocked()) return;
        const bool wanted = shared->wanted.load(std::memory_order_acquire);
        if (!wanted) fadeLeft = 0;
        if (shared->retired == nullptr && fadeLeft == 0)
        {
            if (previous) shared->retired = std::move(previous);
            else if (!wanted) shared->retired = std::move(current);
        }
        if (!wanted || shared->ready == nullptr || previous || fadeLeft > 0) return;
        previous = std::move(current);
        current = std::move(shared->ready);
        fadeLeft = fadeLength;
    }

    void freeRetired()
    {
        std::unique_ptr<Convolver> old;
        const juce::SpinLock::ScopedLockType lock(shared->handover);
        std::swap(old, shared->retired);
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
        freeRetired();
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
    const std::shared_ptr<Shared> shared = std::make_shared<Shared>();
    juce::SharedResourcePointer<Builder> builder;
    std::unique_ptr<Convolver> current, previous; // the audio thread's; previous: the one being faded out
    int fadeLeft = 0, fadeLength = 1;
    juce::AudioBuffer<float> response, wet, delay;
    double responseRate = 0.0, rate = 48000.0;
    std::atomic<double> responseSeconds { 0.0 };
    std::array<float, overviewPoints> peaks {};
    float queuedLength = -1.0f, pendingLength = -1.0f;
    int maximumBlock = 512, delayWrite = 0;
    std::array<eq::Section, 4> filters {};
    eq::Biquad lowCoefficients {}, highCoefficients {};
    float designedLow = -1.0f, designedHigh = -1.0f;
    bool lowOn = false, highOn = false;
};
}
