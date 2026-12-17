#include "AssistantProviders.h"

namespace composer::assistant
{
namespace
{
juce::var object(std::initializer_list<std::pair<const char*, juce::var>> fields)
{
    auto* result = new juce::DynamicObject();
    for (const auto& [name, value] : fields) result->setProperty(name, value);
    return juce::var(result);
}
const char* const systemPrompt =
    "You are the assistant inside Clef, a DAW for film, neo-classical and orchestral composers. Act on the open "
    "project with the tools; read it before changing it. Positions are \"bar.beat.tick\", lengths are quarter-note "
    "beats, pitches are MIDI numbers (60 is middle C). Each change is one undo step. When a tool fails or the "
    "composer refuses, say so and do not retry the same call. Answer briefly, in the composer's language.";

juce::String failure(const juce::String& provider, int status, const juce::var& body)
{
    auto message = body["error"]["message"].toString();
    if (status == 0) return provider + ": could not connect.";
    if (status == 401 || status == 403) return provider + ": the API key was refused.";
    if (status == 429) return provider + ": rate limited." + (message.isNotEmpty() ? " " + message : juce::String());
    return provider + ": " + (message.isNotEmpty() ? message : "HTTP " + juce::String(status) + ".");
}

class Anthropic final : public Adapter
{
public:
    explicit Anthropic(ProviderSettings s) : settings(std::move(s)) {}
    void addUser(const juce::String& text) override
    {
        // After a failed request the turn is still open: the new words join it, so roles keep alternating.
        if (!messages.isEmpty() && messages.getLast()["role"].toString() == "user")
        {
            auto content = messages.getLast()["content"];
            content.append(object({ { "type", "text" }, { "text", text } }));
            return;
        }
        juce::Array<juce::var> content { object({ { "type", "text" }, { "text", text } }) };
        messages.add(object({ { "role", "user" }, { "content", content } }));
    }
    HttpRequest request(const juce::String& key) const override
    {
        juce::Array<juce::var> tools;
        for (const auto& tool : ToolLayer::definitions())
            tools.add(object({ { "name", tool.name }, { "description", tool.description }, { "input_schema", tool.schema } }));
        auto body = object({ { "model", settings.model }, { "max_tokens", 16000 }, { "system", systemPrompt },
                             { "tools", tools }, { "messages", messages } });
        if (settings.effort.isNotEmpty()) body.getDynamicObject()->setProperty("output_config", object({ { "effort", settings.effort } }));
        juce::String headers = "content-type: application/json\r\nanthropic-version: 2023-06-01\r\nx-api-key: " + key;
        // These models may decline a request; the API then retries it on a fallback model it chooses.
        if (juce::StringArray { "claude-opus-5-5", "claude-sonnet-5-5", "claude-fable-5-2" }.contains(settings.model))
        {
            body.getDynamicObject()->setProperty("fallbacks", "default");
            headers << "\r\nanthropic-beta: server-side-fallback-2026-07-01";
        }
        return { settings.endpoint.trimCharactersAtEnd("/") + "/v1/messages", headers, juce::JSON::toString(body, true) };
    }
    Reply read(int status, const juce::String& text) override
    {
        const auto body = juce::JSON::parse(text);
        if (status != 200 || !body["content"].isArray()) return { {}, {}, failure("Anthropic", status, body) };
        const auto stop = body["stop_reason"].toString();
        if (stop == "refusal") return { {}, {}, "Anthropic: the model declined this request." };
        Reply reply;
        for (const auto& block : *body["content"].getArray())
        {
            if (block["type"].toString() == "text") reply.text << block["text"].toString();
            else if (block["type"].toString() == "tool_use")
                reply.calls.push_back({ block["id"].toString(), block["name"].toString(), block["input"] });
        }
        // A truncated reply may carry half a tool call: run none of it and keep it out of the conversation.
        if (stop == "max_tokens" && !reply.calls.empty()) return { {}, {}, "Anthropic: the reply was cut off. Ask for a smaller step." };
        messages.add(object({ { "role", "assistant" }, { "content", body["content"] } }));
        return reply;
    }
    void addResults(const std::vector<ToolResult>& results) override
    {
        juce::Array<juce::var> content;
        for (const auto& result : results)
            content.add(object({ { "type", "tool_result" }, { "tool_use_id", result.id }, { "content", result.content }, { "is_error", result.failed } }));
        messages.add(object({ { "role", "user" }, { "content", content } }));
    }

    void setEffort(const juce::String& effort) override { settings.effort = effort; }

private:
    ProviderSettings settings;
    juce::Array<juce::var> messages;
};

class OpenAI final : public Adapter
{
public:
    explicit OpenAI(ProviderSettings s) : settings(std::move(s))
    {
        messages.add(object({ { "role", "system" }, { "content", systemPrompt } }));
    }
    void addUser(const juce::String& text) override { messages.add(object({ { "role", "user" }, { "content", text } })); }
    HttpRequest request(const juce::String& key) const override
    {
        juce::Array<juce::var> tools;
        for (const auto& tool : ToolLayer::definitions())
            tools.add(object({ { "type", "function" }, { "function", object({ { "name", tool.name }, { "description", tool.description },
                                                                                { "parameters", tool.schema } }) } }));
        const auto body = object({ { "model", settings.model }, { "messages", messages }, { "tools", tools } });
        if (settings.effort.isNotEmpty()) body.getDynamicObject()->setProperty("reasoning_effort", settings.effort);
        juce::String headers = "content-type: application/json";
        if (key.isNotEmpty()) headers << "\r\nauthorization: Bearer " << key;
        return { settings.endpoint.trimCharactersAtEnd("/") + "/chat/completions", headers, juce::JSON::toString(body, true) };
    }
    Reply read(int status, const juce::String& text) override
    {
        const auto body = juce::JSON::parse(text);
        const auto message = body["choices"][0]["message"];
        if (status != 200 || !message.isObject()) return { {}, {}, failure("Provider", status, body) };
        Reply reply;
        reply.text = message["content"].toString();
        if (const auto* calls = message["tool_calls"].getArray())
            for (const auto& call : *calls)
            {
                auto arguments = juce::JSON::parse(call["function"]["arguments"].toString());
                reply.calls.push_back({ call["id"].toString(), call["function"]["name"].toString(), arguments });
            }
        if (body["choices"][0]["finish_reason"].toString() == "length" && !reply.calls.empty())
            return { {}, {}, "Provider: the reply was cut off. Ask for a smaller step." };
        messages.add(message);
        return reply;
    }
    void addResults(const std::vector<ToolResult>& results) override
    {
        for (const auto& result : results)
            messages.add(object({ { "role", "tool" }, { "tool_call_id", result.id }, { "content", result.content } }));
    }

    void setEffort(const juce::String& effort) override { settings.effort = effort; }

private:
    ProviderSettings settings;
    juce::Array<juce::var> messages;
};
}

std::unique_ptr<Adapter> makeAdapter(const ProviderSettings& settings)
{
    if (settings.provider == "openai") return std::make_unique<OpenAI>(settings);
    return std::make_unique<Anthropic>(settings);
}
juce::String providerName(const juce::String& provider) { return provider == "openai" ? "OpenAI-compatible" : "Anthropic"; }
}
