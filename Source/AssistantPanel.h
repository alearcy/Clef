#pragma once
#include "Assistant.h"
#include "ComposerTheme.h"

namespace composer
{
// D89: the Assistant drawer, docked right like the Browser and the Playlist. It shows the conversation and
// the calls of the assistant and of MCP clients; the host runs every action through its command.
class AssistantPanel final : public juce::Component
{
public:
    static constexpr int width = 340;
    enum class State { ready, off, noKey };
    explicit AssistantPanel(assistant::Assistant&);
    void setState(State, const juce::String& modelName, const juce::String& provider, const juce::String& effort = {});
    void refresh();
    juce::TextEditor& message() { return input; }
    std::function<void()> onClose, onTurnOn, onAddKey, onStop, onNewConversation;
    std::function<void(juce::Component&)> onModelMenu;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    struct Conversation final : juce::Component
    {
        explicit Conversation(assistant::Assistant& a) : chat(a) {}
        // Lays the entries out for `width` and returns the height; with a Graphics it also paints them.
        int layout(juce::Graphics*, int width);
        void paint(juce::Graphics& g) override { layout(&g, getWidth()); }
        void mouseUp(const juce::MouseEvent&) override;
        assistant::Assistant& chat;
        std::vector<std::pair<juce::Rectangle<int>, size_t>> rows;
    };
    assistant::Assistant& chat;
    State state = State::off;
    juce::Rectangle<int> well;
    juce::String providerName;
    juce::Label title, empty, caption;
    style::ToolButton close { style::Icon::close, "Close the Assistant" };
    juce::TextButton model, fresh { "+" }, action, stop, retry { "Retry" };
    juce::TextEditor input;
    juce::Viewport viewport;
    Conversation conversation;
};

// D89: the confirmation over the window: who asks, what will happen, Refuse and Allow or Delete. Escape
// refuses; no key allows, so a keystroke meant for the editor never writes or deletes.
class AssistantQuestion final : public juce::Component
{
public:
    AssistantQuestion(ToolLayer::Question, std::function<void(bool, juce::File)>);
    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;
    void answer(bool allowed);
    juce::TextButton refuseButton { "Refuse" }, allowButton, changeButton { juce::String::fromUTF8("Change\xe2\x80\xa6") };

private:
    juce::Rectangle<int> box() const;
    juce::AttributedString text() const;
    ToolLayer::Question question;
    juce::File folder;
    std::function<void(bool, juce::File)> done;
    std::unique_ptr<juce::FileChooser> chooser;
};
}
