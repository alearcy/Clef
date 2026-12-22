// D139: Dettato behind the transcription boundary: the network pass into an analysis, and the decode of an
// analysis with the composer's settings (Spec D139 › Engine). The only file that joins the engine to Clef.
#include "DettatoAnalysis.h"
#include "DettatoGrouper.h"
#include "DettatoRuntime.h"
#include "TranscriptionBackend.h"
#include "TranscriptionJob.h"
#include <stdexcept>

namespace composer::transcription
{
namespace
{
constexpr double minimumLength = 0.03; // pipeline.MIN_END_S: every pitched note lasts at least 30 ms
constexpr double drumHitLength = 0.1;

struct DettatoAnalysis final : Analysis
{
    dettato::Analysis data;
    size_t bytes() const override { return data.bytes(); }
};

class DettatoBackend final : public TranscriptionBackend
{
public:
    juce::Result load(const std::atomic<bool>&) override
    {
        const auto folder = dettatoModelFolder();
        if (!dettato::Runtime::complete(folder.getFullPathName().toStdString()))
            return juce::Result::fail("The transcription models are missing from " + folder.getFullPathName() + ".");
        return guarded([&]
        {
            const auto cache = juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Library/Caches/Clef/CoreML");
            cache.createDirectory();
            runtime = std::make_unique<dettato::Runtime>(folder.getFullPathName().toStdString(),
                                                         juce::jlimit(1, 4, juce::SystemStats::getNumCpus() - 2),
                                                         cache.getFullPathName().toStdString());
            runtime->transcriberBatch(); // creates the transcriber's session: the Core ML compilation happens here
        });
    }

    juce::Result analyse(const Audio& audio, const juce::File& folder, const std::atomic<bool>& cancel,
                         const std::function<void(float)>& progress, std::shared_ptr<Analysis>& analysis) override
    {
        if (!runtime) return juce::Result::fail("The transcription models are not loaded.");
        auto result = std::make_shared<DettatoAnalysis>();
        bool finished = false;
        const auto ran = guarded([&]
        {
            const auto resampler = [](const std::vector<float>& x, double from, double to) { return resample(x, from, to); };
            finished = dettato::analyse(*runtime, audio.samples, audio.drumSamples.empty() ? nullptr : &audio.drumSamples,
                                        folder.getFullPathName().toStdString(), resampler, cancel, progress, result->data);
        });
        if (ran.failed()) return ran;
        if (!finished) return juce::Result::fail("Cancelled.");
        analysis = std::move(result);
        return juce::Result::ok();
    }

    juce::Result decode(const Analysis& base, const Settings& settings, const std::atomic<bool>& cancel, std::vector<Note>& notes) override
    {
        if (!runtime) return juce::Result::fail("The transcription models are not loaded.");
        const auto* analysis = dynamic_cast<const DettatoAnalysis*>(&base);
        if (analysis == nullptr) return juce::Result::fail("The analysis is not Dettato's.");
        notes.clear();
        bool cancelled = false;
        const auto ran = guarded([&] { cancelled = !decodeInto(analysis->data, settings, cancel, notes); });
        if (ran.failed()) return ran;
        return cancelled ? juce::Result::fail("Cancelled.") : juce::Result::ok();
    }

private:
    template <typename Work>
    static juce::Result guarded(Work&& work)
    {
        try
        {
            work();
            return juce::Result::ok();
        }
        catch (const std::exception& e)
        {
            return juce::Result::fail(juce::String("The transcription engine failed: ") + e.what());
        }
    }

    bool decodeInto(const dettato::Analysis& a, const Settings& settings, const std::atomic<bool>& cancel, std::vector<Note>& notes)
    {
        using namespace dettato;
        Thresholds th;
        th.onset = settings.onset;
        th.offset = settings.offset;
        th.frame = settings.frame;
        th.secondVoice = settings.twoVoices ? settings.secondVoice : 0.0;
        th.lowFrames = settings.lowFrames;
        th.suppression = settings.suppression;
        th.offsetStart = settings.offsetStart;
        const auto raw = decodeNotes(a.maps, th);

        std::vector<dettato::Note> pitched;
        if (settings.repair && !raw.empty())
        {
            const auto ev = evidence(a.maps, a.hidden.view(), raw);
            std::vector<int> order;
            const auto inputs = repairInputs(raw, order);
            std::vector<float> sorted;
            sorted.reserve(ev.size());
            for (const auto i : order)
                sorted.insert(sorted.end(), ev.begin() + static_cast<std::ptrdiff_t>(i) * evidenceWidth,
                              ev.begin() + static_cast<std::ptrdiff_t>(i + 1) * evidenceWidth);
            const auto batches = repairBatches(inputs, sorted);
            std::vector<RepairOutput> outputs;
            for (const auto& batch : batches)
            {
                if (cancel.load()) return false;
                outputs.push_back(runtime->repair(batch));
            }
            pitched = applyRepairs(inputs, repairEdits(inputs, batches, outputs), settings.keep, settings.insert);
        }
        else
            for (const auto& n : raw) pitched.push_back({ n.onset, n.offset, n.pitch, n.confidence, false });
        if (settings.shortestNote > 0)
            std::erase_if(pitched, [&](const dettato::Note& n) { return n.offset - n.onset < settings.shortestNote; });

        const auto ratio = a.tuning.shift != 0 ? a.tuning.ratio : 1.0; // back from the retuned audio's time
        if (settings.detectInstruments && !pitched.empty())
        {
            const auto features = noteFeatures(pitched, a.subMaps, a.subHidden.view(), a.subStem.view(), th);
            const auto windows = groupWindows(features, a.audio);
            std::vector<GroupOutput> outputs;
            for (size_t first = 0; first < windows.size(); first += groupBatch)
            {
                if (cancel.load()) return false;
                std::vector<const GroupWindow*> batch;
                for (auto i = first; i < std::min(windows.size(), first + groupBatch); ++i) batch.push_back(&windows[i]);
                for (auto& output : runtime->group(batch)) outputs.push_back(std::move(output));
            }
            for (const auto& track : groupTracks(features, windows, outputs, runtime->trackHead(), ratio, settings.smallestTrack))
                for (const auto& n : track.notes)
                    notes.push_back({ n.onset, n.offset, n.pitch, instrument(track.instrument).program, 0 });
        }
        else
            for (const auto& n : pitched)
                notes.push_back({ n.onset * ratio, std::max(n.offset, n.onset + minimumLength) * ratio, n.pitch, settings.instrument, 0 });

        if (settings.drums && a.drums)
            for (const auto& hit : decodeDrums(a.drumOnset, a.drumVelocity, a.drumFrames, settings.drumThreshold, settings.drumGap))
                notes.push_back({ hit.onset, hit.onset + drumHitLength, hit.key, drumKit,
                                  juce::jlimit(1, 127, static_cast<int>(std::lround(hit.velocity * 127.0))) });
        return true;
    }

    std::unique_ptr<dettato::Runtime> runtime;
};
}

std::unique_ptr<TranscriptionBackend> makeDettatoBackend() { return std::make_unique<DettatoBackend>(); }

juce::File dettatoModelFolder()
{
    if (const auto custom = juce::SystemStats::getEnvironmentVariable("CLEF_DETTATO_MODELS", {}); custom.isNotEmpty())
        return juce::File(custom);
    return juce::File::getSpecialLocation(juce::File::currentApplicationFile).getChildFile("Contents/Resources/Dettato");
}
}
