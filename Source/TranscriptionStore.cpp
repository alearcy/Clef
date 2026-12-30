// D139: the kept transcriptions and the Adjust decode. See TranscriptionStore.h.
#include "TranscriptionStore.h"
#include <set>

namespace composer::transcription
{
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
    if (record.orchestra) // one for each audio part
        std::erase_if(records, [&](const auto& r) { return r->orchestra && r->parts.front().audio == record.parts.front().audio; });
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

namespace
{
const KeptPart* heardIn(const Record& record, const juce::ValueTree& audio, const audioAnalysis::Region& now)
{
    constexpr double slack = 0.01; // file seconds
    for (const auto& part : record.parts)
        if (part.audio == audio && part.region.file.getFileName() == now.file.getFileName() && part.region.reversed == now.reversed
            && part.region.fileFrom <= now.fileFrom + slack && part.region.fileTo >= now.fileTo - slack) return &part;
    return nullptr;
}
}

const Record* Store::hearing(const juce::ValueTree& audio, const audioAnalysis::Region& now) const
{
    const Record* found = nullptr;
    for (const auto& r : records)
        if (heardIn(*r, audio, now) != nullptr && (found == nullptr || r->orchestra || !found->orchestra)) found = r.get();
    return found;
}

int Store::orchestraRecord(const juce::ValueTree& audio, const audioAnalysis::Region& now)
{
    const auto* from = hearing(audio, now);
    if (from == nullptr || from->orchestra) return from == nullptr ? 0 : from->id;
    Record own;
    own.settings = from->settings;
    own.parts = { *heardIn(*from, audio, now) };
    own.orchestra = true;
    return add(std::move(own));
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
    // An analysis two records share (Adjust and Orchestra, D154) counts once.
    size_t total = 0;
    std::set<const Analysis*> counted;
    for (const auto& r : records)
        for (const auto& part : r->parts)
            total += part.samples.size() * sizeof(float) + (part.analysis && counted.insert(part.analysis.get()).second ? part.analysis->bytes() : 0);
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
            backend = engine();
            answer.status = backend->load(cancel);
            loaded = answer.status.wasOk();
        }
        for (size_t i = 0; answer.status.wasOk() && i < request->parts.size(); ++i)
        {
            Result result;
            answer.status = decodePart(*backend, *request->parts[i].first, request->settings, request->parts[i].second.first, request->parts[i].second.second, cancel, result);
            if (answer.status.failed()) break;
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
