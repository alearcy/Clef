// D131: the only file that includes the engine (muscriptor.cpp, C++23; D130).
#include "TranscriptionBackend.h"
#include <muscriptor/muscriptor.hpp>
#include <optional>

namespace composer::transcription
{
static_assert(static_cast<int>(msl::InstrumentGroup::AcousticPiano) == 0);
static_assert(static_cast<int>(msl::InstrumentGroup::Violin) == 9);
static_assert(static_cast<int>(msl::InstrumentGroup::Trumpet) == 19);
static_assert(static_cast<int>(msl::InstrumentGroup::Flutes) == 31);
static_assert(static_cast<int>(msl::InstrumentGroup::Drums) == 36);

namespace
{
class MuscriptorBackend final : public TranscriptionBackend
{
public:
    juce::Result load(const juce::File& model, const std::atomic<bool>& cancel) override
    {
        msl::LoadOptions options;
        options.should_cancel = [&cancel] { return cancel.load(); };
        auto loaded = msl::Transcriber::load(model.getFullPathName().toStdString(), options);
        if (!loaded) return failure("The transcription model could not be loaded", loaded.error());
        transcriber.emplace(std::move(*loaded));
        return juce::Result::ok();
    }

    juce::Result transcribe(const std::vector<float>& samples, const std::vector<int>& instrumentIds,
                            const std::atomic<bool>& cancel, const std::function<void(float)>& progress,
                            std::vector<Note>& notes) override
    {
        if (!transcriber) return juce::Result::fail("The transcription model is not loaded.");
        msl::TranscribeOptions options;
        for (const auto id : instrumentIds) options.instruments.push_back(static_cast<msl::InstrumentGroup>(id));
        options.should_cancel = [&cancel] { return cancel.load(); };
        // Only the conditioning front-end runs on the CPU with a GPU; leave the audio threads their cores.
        options.n_threads = juce::jlimit(1, 4, juce::SystemStats::getNumCpus() - 2);
        auto result = transcriber->transcribe(samples, options, [&](const msl::TranscriptionUpdate& update)
        {
            progress(update.progress);
            return !cancel.load();
        });
        if (!result) return failure("The audio could not be transcribed", result.error());
        notes.clear();
        for (const auto& note : *result)
        {
            const auto group = note.is_drum ? std::optional { msl::InstrumentGroup::Drums } : msl::instrumentGroupFor(note.program);
            if (!group) continue;
            notes.push_back({ note.onset, note.offset, note.pitch, static_cast<int>(*group), 100 });
        }
        return juce::Result::ok();
    }

private:
    static juce::Result failure(const juce::String& what, msl::Error error)
    {
        return juce::Result::fail(what + ": " + juce::String(msl::describe(error)) + ".");
    }
    std::optional<msl::Transcriber> transcriber;
};
}

std::unique_ptr<TranscriptionBackend> makeMuscriptorBackend() { return std::make_unique<MuscriptorBackend>(); }
}
