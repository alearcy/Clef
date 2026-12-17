#include "Assistant.h"

namespace composer::assistant
{
Assistant::Assistant(ToolLayer& layer) : juce::Thread("Clef assistant"), tools(layer)
{
    transport = [this](const HttpRequest& request, juce::String& body) { return post(request, body); };
    adapter = makeAdapter(current);
}
Assistant::~Assistant()
{
    signalThreadShouldExit();
    stopRequested = true;
    {
        const juce::ScopedLock lock(streamLock);
        if (stream != nullptr) stream->cancel();
    }
    stopThread(10000);
}
void Assistant::configure(const ProviderSettings& next, std::function<juce::String()> key)
{
    readKey = std::move(key);
    if (running) return; // the host changes settings between turns
    if (next.provider == current.provider && next.model == current.model && next.endpoint == current.endpoint)
    {
        // D132: a new effort applies from the next request and keeps the conversation.
        if (next.effort != current.effort && adapter != nullptr) adapter->setEffort(next.effort);
        current.effort = next.effort;
        return;
    }
    current = next;
    newConversation();
}
void Assistant::newConversation()
{
    if (running) return;
    waitForThreadToExit(10000);
    adapter = makeAdapter(current);
    entries.clear();
    retryable = false;
    changed();
}
void Assistant::send(const juce::String& text)
{
    if (running || text.trim().isEmpty()) return;
    waitForThreadToExit(10000);
    entries.push_back({ Entry::Kind::user, text.trim() });
    adapter->addUser(text.trim());
    startTurn();
}
void Assistant::retry()
{
    if (!canRetry()) return;
    waitForThreadToExit(10000);
    if (!entries.empty() && entries.back().kind == Entry::Kind::error) entries.pop_back();
    startTurn();
}
void Assistant::startTurn()
{
    apiKey = readKey ? readKey() : juce::String();
    running = true;
    retryable = false;
    stopRequested = false;
    startThread();
    changed();
}
void Assistant::stop()
{
    if (!running) return;
    stopRequested = true;
    {
        const juce::ScopedLock lock(streamLock);
        if (stream != nullptr) stream->cancel();
    }
    if (onStop) onStop();
}
void Assistant::toggle(size_t index)
{
    if (index < entries.size() && entries[index].kind == Entry::Kind::call) entries[index].open = !entries[index].open;
    changed();
}
void Assistant::addExternalCall(const juce::String& client, const juce::String& tool, const juce::var& data,
                                bool ok, const juce::String& summary, const juce::String& undoName)
{
    const auto* definition = ToolLayer::definition(tool);
    Entry entry { Entry::Kind::call, definition != nullptr ? definition->title : tool, summary,
                  juce::JSON::toString(data, false).substring(0, 1200), undoName, client };
    entry.status = ok ? Entry::Status::done : Entry::Status::failed;
    entries.push_back(std::move(entry));
    changed();
}
juce::String Assistant::statusLine() const
{
    if (!running) return {};
    for (auto entry = entries.rbegin(); entry != entries.rend(); ++entry)
        if (entry->kind == Entry::Kind::call && entry->client.isEmpty() && entry->status == Entry::Status::running)
            return "Assistant: " + entry->text.toLowerCase() + juce::String::fromUTF8("\xe2\x80\xa6");
    return juce::String::fromUTF8("Assistant working\xe2\x80\xa6");
}
void Assistant::changed()
{
    if (onChanged) onChanged();
}
bool Assistant::onMessageThread(std::function<void()> work)
{
    auto done = std::make_shared<juce::WaitableEvent>();
    juce::MessageManager::callAsync([done, work = std::move(work), alive = std::weak_ptr<int>(lifetime)]
    {
        if (!alive.expired()) work();
        done->signal();
    });
    while (!done->wait(20))
        if (threadShouldExit()) return false;
    return true;
}
int Assistant::post(const HttpRequest& request, juce::String& body)
{
    juce::WebInputStream web(juce::URL(request.url).withPOSTData(request.body), true);
    web.withExtraHeaders(request.headers).withConnectionTimeout(600000).withNumRedirectsToFollow(0);
    {
        const juce::ScopedLock lock(streamLock);
        if (stopRequested) return 0;
        stream = &web;
    }
    const bool connected = web.connect(nullptr);
    if (connected) body = web.readEntireStreamAsString();
    const int status = connected ? web.getStatusCode() : 0;
    const juce::ScopedLock lock(streamLock);
    stream = nullptr;
    return status;
}
void Assistant::run()
{
    const auto finish = [this](Entry::Kind kind, const juce::String& text, bool canTryAgain)
    {
        onMessageThread([this, kind, text, canTryAgain]
        {
            if (text.isNotEmpty()) entries.push_back({ kind, text });
            running = false;
            retryable = canTryAgain;
            changed();
        });
    };
    int steps = 0;
    const auto stopped = [&finish, &steps]
    {
        finish(Entry::Kind::note, "Stopped after " + juce::String(steps) + (steps == 1 ? " step." : " steps.")
                                  + (steps > 0 ? juce::String::fromUTF8(" \xe2\x8c\x98Z undoes them one at a time.") : juce::String()), false);
    };
    // A bound on one turn, so a model that never stops calling tools cannot run up a bill unattended.
    for (int round = 0; round < 40 && !threadShouldExit(); ++round)
    {
        juce::String body;
        const auto request = adapter->request(apiKey);
        const int status = transport(request, body);
        if (stopRequested) return stopped();
        const auto reply = adapter->read(status, body);
        if (reply.error.isNotEmpty()) return finish(Entry::Kind::error, reply.error, true);
        if (reply.text.isNotEmpty() && !onMessageThread([this, text = reply.text] { entries.push_back({ Entry::Kind::text, text }); changed(); })) return;
        if (reply.calls.empty()) return finish(Entry::Kind::note, {}, false);
        std::vector<ToolResult> results;
        for (const auto& call : reply.calls)
        {
            if (stopRequested)
            {
                results.push_back({ call.id, "The composer stopped the turn before this call.", true });
                continue;
            }
            auto done = std::make_shared<juce::WaitableEvent>();
            auto outcome = std::make_shared<ToolLayer::Outcome>();
            if (!onMessageThread([this, call, done, outcome]
            {
                const auto* definition = ToolLayer::definition(call.name);
                Entry entry { Entry::Kind::call, definition != nullptr ? definition->title : call.name };
                entry.status = Entry::Status::running;
                const auto index = entries.size();
                entries.push_back(std::move(entry));
                changed();
                const auto answered = [this, index, call, done, outcome, alive = std::weak_ptr<int>(lifetime)](ToolLayer::Outcome result)
                {
                    *outcome = result;
                    if (!alive.expired() && index < entries.size())
                    {
                        auto& row = entries[index];
                        row.status = result.ok ? Entry::Status::done : Entry::Status::failed;
                        row.summary = result.summary;
                        row.detail = juce::JSON::toString(call.arguments, false).substring(0, 800);
                        row.undoName = result.undoName;
                        changed();
                    }
                    done->signal();
                };
                // Stop pressed after this call was queued: it does not run.
                if (stopRequested) return answered({ false, juce::var("The composer stopped the turn before this call."), "Stopped", {} });
                tools.call(call.name, call.arguments, juce::String::fromUTF8("ASSISTANT \xc2\xb7 ") + providerName(current.provider) + juce::String::fromUTF8(" \xc2\xb7 ") + current.model,
                           answered);
            })) return;
            while (!done->wait(20))
                if (threadShouldExit()) return;
            if (outcome->ok) ++steps;
            results.push_back({ call.id, outcome->text(), !outcome->ok });
        }
        // Every call is answered, so the conversation stays valid for the next turn.
        adapter->addResults(results);
        if (stopRequested) return stopped();
    }
    if (!threadShouldExit()) finish(Entry::Kind::error, "Stopped: too many steps in one turn. Retry to continue.", true);
}
}
