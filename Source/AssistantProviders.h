#pragma once
#include "ToolLayer.h"

namespace composer::assistant
{
// D89: one adapter per protocol. An adapter owns the conversation in the provider's own shape (assistant turns
// are kept and sent back exactly as received) and turns it into requests and replies. No network here.
struct ProviderSettings
{
    juce::String provider { "anthropic" }; // or "openai": any OpenAI-compatible Chat Completions endpoint
    juce::String model { "claude-opus-5-5" };
    juce::String endpoint { "https://api.anthropic.com" };
    // D132: how hard the model reasons, "low", "medium" or "high"; empty leaves it to the provider.
    juce::String effort { "medium" };
};
struct HttpRequest { juce::String url, headers, body; };
struct ToolRequest { juce::String id, name; juce::var arguments; };
struct Reply
{
    juce::String text;
    std::vector<ToolRequest> calls;
    juce::String error; // nothing was added to the conversation; the same request can be sent again
};
struct ToolResult { juce::String id; juce::String content; bool failed = false; };

class Adapter
{
public:
    virtual ~Adapter() = default;
    virtual void addUser(const juce::String&) = 0;
    virtual HttpRequest request(const juce::String& key) const = 0;
    virtual Reply read(int status, const juce::String& body) = 0;
    virtual void addResults(const std::vector<ToolResult>&) = 0; // every call of the last reply, in one go
    virtual void setEffort(const juce::String&) = 0; // D132: the next request uses it; the conversation stays
};
std::unique_ptr<Adapter> makeAdapter(const ProviderSettings&);
juce::String providerName(const juce::String& provider);
}
