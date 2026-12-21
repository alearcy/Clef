#pragma once
// UI11: the kit's dialog. It replaces every stock JUCE message box and prompt: a solid panel box, 480 wide and
// centred over the dimmed window it covers, with a heading, secondary text, optional text fields and choices,
// and a row of buttons bottom right. Included at the end of ComposerStyle.h.
#include <functional>
#include <map>
#include <memory>
#include <vector>
#include <juce_gui_basics/juce_gui_basics.h>

namespace composer::style
{
class ScopedDialog;

class Dialog final : public juce::Component, private juce::ComponentListener
{
public:
    // What the buttons and inputs held when a button ran (or the dialog was cancelled).
    struct Answer
    {
        int result = 0;
        std::map<juce::String, juce::String> texts; // text inputs by id; a choice's item text
        std::map<juce::String, int> indexes;        // a choice's selected index
        juce::String text(const juce::String& id) const;
        int index(const juce::String& id) const;
        // A callback that only wants the button's number can take an int.
        operator int() const { return result; }
    };

    // Built like juce::MessageBoxOptions. Result 0 is the cancelling button: it sits left, and Escape or a click
    // outside the box runs it. The first other button is the primary one: rightmost, with the peacock fill, run by
    // Return; the remaining buttons sit between them, the later ones further left.
    struct Options
    {
        struct Button { juce::String label; int result; bool danger; };
        struct Input
        {
            enum class Kind { text, secret, choice } kind = Kind::text;
            juce::String id, label, text;
            juce::StringArray items;
            int selected = 0;
        };
        juce::String heading, message;
        std::vector<Button> buttons;
        std::vector<Input> inputs;
        juce::Component* anchor = nullptr;
        // A body of the caller's own under the message, at the box's text width and this height.
        std::shared_ptr<juce::Component> content;
        int contentHeight = 0;
        [[nodiscard]] Options withContent(std::shared_ptr<juce::Component> body, int height) const
        { auto copy = *this; copy.content = std::move(body); copy.contentHeight = height; return copy; }
        // A wider box for a body that needs it (D139's Transcribe dialog: 720).
        int boxWidth = 0;
        [[nodiscard]] Options withWidth(int w) const { auto copy = *this; copy.boxWidth = w; return copy; }

        [[nodiscard]] Options withTitle(juce::String text) const { auto copy = *this; copy.heading = std::move(text); return copy; }
        [[nodiscard]] Options withMessage(juce::String text) const { auto copy = *this; copy.message = std::move(text); return copy; }
        [[nodiscard]] Options withAssociatedComponent(juce::Component* component) const { auto copy = *this; copy.anchor = component; return copy; }
        [[nodiscard]] Options withButton(juce::String label, int result, bool danger = false) const
        { auto copy = *this; copy.buttons.push_back({ std::move(label), result, danger }); return copy; }
        [[nodiscard]] Options withTextField(juce::String id, juce::String label, juce::String text, bool secret = false) const
        {
            auto copy = *this;
            Input input;
            input.kind = secret ? Input::Kind::secret : Input::Kind::text;
            input.id = std::move(id); input.label = std::move(label); input.text = std::move(text);
            copy.inputs.push_back(std::move(input));
            return copy;
        }
        [[nodiscard]] Options withChoice(juce::String id, juce::String label, juce::StringArray items, int selected = 0) const
        {
            auto copy = *this;
            Input input;
            input.kind = Input::Kind::choice;
            input.id = std::move(id); input.label = std::move(label); input.items = std::move(items); input.selected = selected;
            copy.inputs.push_back(std::move(input));
            return copy;
        }
    };

    static constexpr int width = 480;

    // The owner keeps the returned handle: dropping it (or its owner going away) closes the dialog without an answer.
    static ScopedDialog showScopedAsync(Options, std::function<void(const Answer&)> done);
    // A notice with one OK button, nobody keeps it.
    static void notify(juce::Component* anchor, juce::String heading, juce::String message);
    // The dialog on top, for tests and for code that must not open a second one.
    static Dialog* frontmost();

    ~Dialog() override;
    // Runs the button with this result as a click does; false when no button has it.
    bool answer(int result);
    bool isOpen() const { return !finished; }
    juce::Rectangle<int> box() const;
    // The body asks for a new height (a section opened); the box grows or shrinks around it. The body gets at most
    // what fits in the window less 24: a taller body scrolls itself.
    void setContentHeight(int);
    // The body's caller-side handle to its dialog, for setContentHeight.
    static Dialog* containing(juce::Component* body);
    const Options& options() const { return config; }
    juce::TextButton* button(int result);
    juce::TextEditor* editor(const juce::String& id);
    juce::ComboBox* choice(const juce::String& id);

    void paint(juce::Graphics&) override;
    void resized() override;
    void lookAndFeelChanged() override;
    void mouseDown(const juce::MouseEvent&) override;
    bool keyPressed(const juce::KeyPress&) override;

private:
    friend class ScopedDialog;
    struct Layout
    {
        juce::Rectangle<int> box, heading, message, content, buttons;
        std::vector<juce::Rectangle<int>> captions, inputs;
    };
    Dialog(Options, std::function<void(const Answer&)>);
    static Dialog* open(Options, std::function<void(const Answer&)>, bool selfOwned);
    Layout layout() const;
    int messageHeight(int textWidth) const;
    int cancelResult() const;
    int primaryResult() const;
    void finish(int result);
    // The owner let go: delete now, or as soon as a callback that is still running returns.
    void release();
    void componentMovedOrResized(juce::Component&, bool, bool) override;
    void componentBeingDeleted(juce::Component&) override;

    Options config;
    std::function<void(const Answer&)> callback;
    struct ButtonSlot { std::unique_ptr<juce::TextButton> button; int result; bool isPrimary = false; bool isDanger = false; };
    std::vector<ButtonSlot> buttons;
    std::vector<std::unique_ptr<juce::Component>> controls; // one per input, in order
    juce::Component::SafePointer<juce::Component> host, previousFocus;
    bool finished = false, finishing = false, deleteAfter = false, selfOwned = false;
};

class ScopedDialog
{
public:
    ScopedDialog() = default;
    explicit ScopedDialog(Dialog* dialog) : dialog(dialog) {}
    ScopedDialog(ScopedDialog&& other) noexcept : dialog(other.dialog) { other.dialog = nullptr; }
    ScopedDialog& operator=(ScopedDialog&& other) noexcept
    {
        if (this != &other) { reset(); dialog = other.dialog; other.dialog = nullptr; }
        return *this;
    }
    ScopedDialog(const ScopedDialog&) = delete;
    ScopedDialog& operator=(const ScopedDialog&) = delete;
    ~ScopedDialog() { reset(); }
    void reset();
    Dialog* get() const { return dialog.getComponent(); }
    // True while the dialog still waits for an answer.
    explicit operator bool() const { return dialog != nullptr && dialog->isOpen(); }

private:
    juce::Component::SafePointer<Dialog> dialog;
};
}
