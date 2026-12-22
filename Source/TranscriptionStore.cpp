// D139: the kept transcriptions and the Adjust decode. See TranscriptionStore.h.
#include "TranscriptionStore.h"

namespace composer::transcription
{
size_t Record::bytes() const
{
    size_t total = 0;
    for (const auto& part : parts) total += (part.analysis ? part.analysis->bytes() : 0) + part.samples.size() * sizeof(float);
    return total;
}

juce::int64 notesHash(const std::vector<juce::ValueTree>& midiParts)
{
    juce::String text;
    for (const auto& part : midiParts) text << part.getChildWithName("SEQUENCE").toXmlString();
    return text.hashCode64();
}

Store::Store(size_t bytesKept) : juce::Thread("Adjust Transcription"), limit(bytesKept) {}

Store::~Store()
{
    cancel.store(true);
    signalThreadShouldExit();
    wake.signal();
    stopThread(-1);
    cancelPendingUpdate();
}

int Store::add(Record record)
{
    record.id = nextId++;
    const auto id = record.id;
    records.push_back(std::make_unique<Record>(std::move(record)));
    while (records.size() > 1 && bytes() > limit) records.erase(records.begin());
    return id;
}

Record* Store::find(int id)
{
    for (auto& r : records) if (r->id == id) return r.get();
    return nullptr;
}

Record* Store::recordOf(const juce::ValueTree& midiPart)
{
    for (auto& r : records)
        if (std::find(r->midiParts.begin(), r->midiParts.end(), midiPart) != r->midiParts.end()) return r.get();
    return nullptr;
}

void Store::remove(int id)
{
    records.erase(std::remove_if(records.begin(), records.end(), [id](const auto& r) { return r->id == id; }), records.end());
}

void Store::prune(const std::function<bool(const Record&)>& alive)
{
    records.erase(std::remove_if(records.begin(), records.end(), [&](const auto& r) { return !alive(*r); }), records.end());
}

size_t Store::bytes() const
{
    size_t total = 0;
    for (const auto& r : records) total += r->bytes();
    return total;
}

void Store::clear() { records.clear(); }

void Store::decode(int id, Settings settings, std::function<void(juce::Result, std::vector<Result>, double)> done)
{
    const auto* record = find(id);
    if (record == nullptr) { done(juce::Result::fail("The analysis is no longer kept."), {}, 0); return; }
    Request request;
    request.id = id;
    request.settings = std::move(settings);
    request.settings.tempo.set = false; // Adjust changes the notes; the tempo stays as the transcription wrote it
    for (const auto& part : record->parts)
    {
        request.parts.push_back({ part.analysis, { part.samples, part.region.stretch } });
        request.beats.push_back(part.beats);
    }
    request.done = std::move(done);
    {
        const juce::ScopedLock held(lock);
        pending = std::move(request);
        ++generation;
    }
    if (!isThreadRunning()) startThread(juce::Thread::Priority::normal);
    wake.signal();
}

void Store::drop()
{
    const juce::ScopedLock held(lock);
    pending.reset();
    ++generation;
}

void Store::run()
{
    while (!threadShouldExit())
    {
        std::optional<Request> request;
        int ticket = 0;
        {
            const juce::ScopedLock held(lock);
            request.swap(pending);
            ticket = generation;
        }
        if (!request) { wake.wait(-1); continue; }
        busy.store(true);
        const auto started = juce::Time::getMillisecondCounterHiRes();
        Answer answer;
        answer.done = std::move(request->done);
        answer.generation = ticket;
        if (!loaded)
        {
            backend = makeDettatoBackend();
            answer.status = backend->load(cancel);
            loaded = answer.status.wasOk();
        }
        for (size_t i = 0; answer.status.wasOk() && i < request->parts.size(); ++i)
        {
            std::vector<Note> notes;
            answer.status = backend->decode(*request->parts[i].first, request->settings, cancel, notes);
            if (answer.status.failed()) break;
            auto result = analyse(std::move(notes), request->parts[i].second.first, modelSampleRate, request->parts[i].second.second);
            result.beats = request->beats[i];
            answer.results.push_back(std::move(result));
        }
        answer.seconds = (juce::Time::getMillisecondCounterHiRes() - started) / 1000.0;
        busy.store(false);
        {
            const juce::ScopedLock held(lock);
            answered = std::move(answer);
        }
        triggerAsyncUpdate();
    }
}

void Store::handleAsyncUpdate()
{
    std::optional<Answer> answer;
    int current = 0;
    {
        const juce::ScopedLock held(lock);
        answer.swap(answered);
        current = generation;
    }
    if (!answer || answer->generation != current || !answer->done) return; // a newer request is on its way
    answer->done(answer->status, std::move(answer->results), answer->seconds);
}
}
