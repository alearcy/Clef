#include "ComposerStyle.h"

namespace composer::style
{
namespace
{
std::vector<Dialog*>& openDialogs()
{
    static std::vector<Dialog*> list;
    return list;
}
// The content of the window the anchor lives in (a document or dialog window), so the dialog covers exactly
// what the composer sees of that window and never its title bar.
juce::Component* hostFor(juce::Component* anchor)
{
    juce::Component* top = anchor != nullptr ? anchor->getTopLevelComponent() : juce::TopLevelWindow::getActiveTopLevelWindow();
    if (top == nullptr && juce::TopLevelWindow::getNumTopLevelWindows() > 0) top = juce::TopLevelWindow::getTopLevelWindow(0);
    if (auto* window = dynamic_cast<juce::ResizableWindow*>(top))
        if (auto* content = window->getContentComponent()) return content;
    return top;
}
constexpr int pad = 16, headingHeight = 24, rowHeight = 24, controlHeight = 22, captionHeight = 16;
// Dialog text is one step above the body size: a question must read at a glance.
const float messageSize = static_cast<float>(metrics::body) + 1.0f;
juce::String returnGlyph() { return juce::String::fromUTF8(" \xe2\x86\xa9"); }
constexpr int returnIconWidth = 12, returnIconGap = 6;

// A dialog button. The default button ends in a drawn Return arrow, centred on the label's line (a glyph from the
// text font sat below it).
struct DialogButton final : juce::TextButton
{
    DialogButton(const juce::String& text, bool returnIcon) : juce::TextButton(text + (returnIcon ? returnGlyph() : juce::String())), withIcon(returnIcon) {}
    // The text keeps its " ↩" (accessibility, tests); it is drawn as an icon instead of a glyph.
    juce::String label() const { return withIcon ? getButtonText().dropLastCharacters(returnGlyph().length()) : getButtonText(); }
    void paintButton(juce::Graphics& g, bool over, bool down) override
    {
        auto& look = getLookAndFeel();
        look.drawButtonBackground(g, *this, findColour(getToggleState() ? buttonOnColourId : buttonColourId), over, down);
        const auto colour = findColour(getToggleState() ? textColourOnId : textColourOffId).withMultipliedAlpha(isEnabled() ? 1.0f : 0.5f);
        const auto face = font();
        const int textWidth = juce::roundToInt(std::ceil(juce::GlyphArrangement::getStringWidth(face, label()))) + 1; // a pixel short drops the last letter
        const int total = textWidth + (withIcon ? returnIconGap + returnIconWidth : 0);
        auto area = getLocalBounds().withSizeKeepingCentre(std::min(total, getWidth() - 8), getHeight());
        g.setColour(colour);
        g.setFont(face);
        g.drawText(label(), area.removeFromLeft(textWidth), juce::Justification::centred, false);
        if (!withIcon) return;
        area.removeFromLeft(returnIconGap);
        const auto box = area.withSizeKeepingCentre(returnIconWidth, 10).toFloat();
        // Return: down from the right edge, left along the bottom, with an arrowhead at the left.
        juce::Path arrow;
        arrow.startNewSubPath(box.getRight() - 1.0f, box.getY() + 1.0f);
        arrow.lineTo(box.getRight() - 1.0f, box.getCentreY() + 1.5f);
        arrow.lineTo(box.getX() + 1.5f, box.getCentreY() + 1.5f);
        arrow.startNewSubPath(box.getX() + 4.5f, box.getCentreY() - 1.5f);
        arrow.lineTo(box.getX() + 1.5f, box.getCentreY() + 1.5f);
        arrow.lineTo(box.getX() + 4.5f, box.getCentreY() + 4.5f);
        g.strokePath(arrow, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    bool withIcon;
};
}

juce::String Dialog::Answer::text(const juce::String& id) const
{
    const auto found = texts.find(id);
    return found != texts.end() ? found->second : juce::String();
}
int Dialog::Answer::index(const juce::String& id) const
{
    const auto found = indexes.find(id);
    return found != indexes.end() ? found->second : -1;
}

Dialog::Dialog(Options options, std::function<void(const Answer&)> done) : config(std::move(options)), callback(std::move(done))
{
    setTitle(config.heading);
    setWantsKeyboardFocus(true);
    if (config.buttons.empty()) config.buttons.push_back({ "OK", 1, false });
    const auto primary = primaryResult();
    // Cancel first, then the others from the last given to the first: the first given ends up rightmost.
    std::vector<Options::Button> order;
    for (const auto& b : config.buttons) if (b.result == 0) order.push_back(b);
    for (auto it = config.buttons.rbegin(); it != config.buttons.rend(); ++it) if (it->result != 0) order.push_back(*it);
    bool primaryDone = false;
    for (const auto& b : order)
    {
        const bool isPrimary = !primaryDone && b.result == primary;
        primaryDone = primaryDone || isPrimary;
        auto button = std::make_unique<DialogButton>(b.label, isPrimary);
        button->setTitle(b.label);
        button->setWantsKeyboardFocus(false);
        if (isPrimary)
        {
            button->setColour(juce::TextButton::buttonColourId, colours::peacock);
            button->setColour(juce::TextButton::textColourOffId, foregroundFor(colours::peacock));
        }
        if (b.danger)
        {
            button->setColour(juce::TextButton::textColourOffId, colours::danger);
            button->setColour(juce::TextButton::textColourOnId, colours::danger);
        }
        button->onClick = [this, result = b.result] { finish(result); };
        addAndMakeVisible(*button);
        buttons.push_back({ std::move(button), b.result, isPrimary, b.danger });
    }
    if (config.content != nullptr) addAndMakeVisible(*config.content);
    for (const auto& input : config.inputs)
    {
        const auto label = input.label.isNotEmpty() ? input.label : config.heading;
        if (input.kind == Options::Input::Kind::choice)
        {
            auto box = std::make_unique<juce::ComboBox>(input.id);
            box->setTitle(label);
            box->addItemList(input.items, 1);
            box->setSelectedItemIndex(input.selected, juce::dontSendNotification);
            addAndMakeVisible(*box);
            controls.push_back(std::move(box));
            continue;
        }
        auto editor = std::make_unique<juce::TextEditor>(input.id);
        editor->setTitle(label);
        editor->setFont(font());
        editor->setSelectAllWhenFocused(true);
        if (input.kind == Options::Input::Kind::secret) editor->setPasswordCharacter(0x2022);
        editor->setText(input.text, false);
        editor->onReturnKey = [this] { finish(primaryResult()); };
        editor->onEscapeKey = [this] { finish(cancelResult()); };
        addAndMakeVisible(*editor);
        controls.push_back(std::move(editor));
    }
}

Dialog::~Dialog()
{
    std::erase(openDialogs(), this);
    if (host != nullptr) host->removeComponentListener(this);
}

Dialog* Dialog::open(Options options, std::function<void(const Answer&)> done, bool selfOwned)
{
    auto* parent = hostFor(options.anchor);
    if (parent == nullptr) { jassertfalse; return nullptr; }
    // One box at a time over a window: a second question could replace one whose answer the owner is waiting
    // for, so it is answered as cancelled at once instead.
    for (auto* other : openDialogs())
        if (other->host == parent)
        {
            if (done)
            {
                Answer refused;
                refused.result = 0;
                const auto& given = options.buttons;
                if (std::none_of(given.begin(), given.end(), [](const auto& b) { return b.result == 0; }))
                    refused.result = given.empty() ? 1 : given.front().result;
                done(refused);
            }
            return nullptr;
        }
    auto* dialog = new Dialog(std::move(options), std::move(done));
    dialog->selfOwned = selfOwned;
    dialog->host = parent;
    dialog->previousFocus = juce::Component::getCurrentlyFocusedComponent();
    parent->addChildComponent(*dialog);
    dialog->setBounds(parent->getLocalBounds());
    dialog->setVisible(true);
    dialog->toFront(true);
    motion::fadeIn(*dialog); // UI13: in over `base`; finish() fades it out over `fast`
    parent->addComponentListener(dialog);
    openDialogs().push_back(dialog);
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<Dialog>(dialog)]
    {
        if (safe == nullptr || !safe->isOpen() || !safe->isShowing()) return;
        for (auto& control : safe->controls)
            if (auto* editor = dynamic_cast<juce::TextEditor*>(control.get())) { editor->grabKeyboardFocus(); return; }
        safe->grabKeyboardFocus();
    });
    return dialog;
}

ScopedDialog Dialog::showScopedAsync(Options options, std::function<void(const Answer&)> done)
{
    return ScopedDialog(open(std::move(options), std::move(done), false));
}

void Dialog::notify(juce::Component* anchor, juce::String heading, juce::String message)
{
    open(Options().withTitle(std::move(heading)).withMessage(std::move(message)).withAssociatedComponent(anchor).withButton("OK", 1), nullptr, true);
}

Dialog* Dialog::frontmost() { return openDialogs().empty() ? nullptr : openDialogs().back(); }

int Dialog::primaryResult() const
{
    for (const auto& b : config.buttons) if (b.result != 0) return b.result;
    return 0;
}
int Dialog::cancelResult() const
{
    for (const auto& b : config.buttons) if (b.result == 0) return 0;
    return primaryResult();
}

bool Dialog::answer(int result)
{
    if (finished || button(result) == nullptr) return false;
    finish(result);
    return true;
}

void Dialog::finish(int result)
{
    if (finished || finishing) return;
    finishing = true;
    Answer reply;
    reply.result = result;
    for (size_t i = 0; i < controls.size(); ++i)
    {
        const auto& id = config.inputs[i].id;
        if (auto* editor = dynamic_cast<juce::TextEditor*>(controls[i].get())) reply.texts[id] = editor->getText();
        else if (auto* box = dynamic_cast<juce::ComboBox*>(controls[i].get()))
        {
            reply.texts[id] = box->getText();
            reply.indexes[id] = box->getSelectedItemIndex();
        }
    }
    auto done = std::move(callback);
    callback = nullptr;
    finished = true;
    std::erase(openDialogs(), this);
    if (host != nullptr)
    {
        host->removeComponentListener(this);
        if (isShowing()) motion::crossFade(*host, getBounds(), motion::fast, motion::Curve::in);
        host->removeChildComponent(this);
        // Back to where the composer was typing, before the answer may open another dialog.
        if (previousFocus != nullptr && previousFocus->isShowing()) previousFocus->grabKeyboardFocus();
    }
    setVisible(false);
    if (done) done(reply);
    finishing = false;
    if (selfOwned || deleteAfter)
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<Dialog>(this)] { delete safe.getComponent(); });
}

void Dialog::release()
{
    if (finishing) deleteAfter = true;
    else delete this;
}

void Dialog::componentMovedOrResized(juce::Component& parent, bool, bool) { setBounds(parent.getLocalBounds()); }
void Dialog::componentBeingDeleted(juce::Component&)
{
    host = nullptr;
    if (selfOwned && !finished)
    {
        finished = true;
        std::erase(openDialogs(), this);
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<Dialog>(this)] { delete safe.getComponent(); });
    }
}

juce::TextButton* Dialog::button(int result)
{
    for (auto& slot : buttons) if (slot.result == result) return slot.button.get();
    return nullptr;
}
juce::TextEditor* Dialog::editor(const juce::String& id)
{
    for (auto& control : controls) if (control->getName() == id) return dynamic_cast<juce::TextEditor*>(control.get());
    return nullptr;
}
juce::ComboBox* Dialog::choice(const juce::String& id)
{
    for (auto& control : controls) if (control->getName() == id) return dynamic_cast<juce::ComboBox*>(control.get());
    return nullptr;
}

namespace
{
// The heading wraps over several lines rather than being cut: a track or preset name may be long.
juce::AttributedString headingText(const juce::String& heading)
{
    juce::AttributedString text;
    text.append(heading, font(static_cast<float>(metrics::heading) + 2.0f).boldened(), colours::text);
    text.setWordWrap(juce::AttributedString::byWord);
    return text;
}
int laidOutHeight(const juce::AttributedString& text, int textWidth)
{
    juce::TextLayout laid;
    laid.createLayout(text, static_cast<float>(textWidth));
    return static_cast<int>(std::ceil(laid.getHeight()));
}
}

int Dialog::messageHeight(int textWidth) const
{
    if (config.message.isEmpty()) return 0;
    juce::AttributedString text;
    text.append(config.message, font(messageSize), colours::secondary);
    text.setWordWrap(juce::AttributedString::byWord);
    juce::TextLayout laid;
    laid.createLayout(text, static_cast<float>(textWidth));
    return static_cast<int>(std::ceil(laid.getHeight()));
}

Dialog::Layout Dialog::layout() const
{
    Layout out;
    const int boxWidth = std::max(240, std::min(config.boxWidth > 0 ? config.boxWidth : width, getWidth() - 24));
    const int textWidth = boxWidth - 2 * pad;
    const int message = messageHeight(textWidth);
    // Labels name the inputs only when there are several; one input is named by the heading and the text.
    const bool captioned = config.inputs.size() > 1
        && std::any_of(config.inputs.begin(), config.inputs.end(), [](const auto& input) { return input.label.isNotEmpty(); });
    const int heading = std::max(headingHeight, laidOutHeight(headingText(config.heading), textWidth) + 4);
    int height = pad + heading + (message > 0 ? 8 + message : 0) + 20 + rowHeight + pad;
    height += static_cast<int>(config.inputs.size()) * (12 + (captioned ? captionHeight : 0) + rowHeight);
    const int body = config.content == nullptr ? 0
        : std::max(0, std::min(config.contentHeight, getHeight() - 24 - height - 16));
    if (config.content != nullptr) height += 16 + body;
    out.box = getLocalBounds().withSizeKeepingCentre(boxWidth, height);
    auto area = out.box.reduced(pad);
    out.heading = area.removeFromTop(heading);
    if (message > 0) { area.removeFromTop(8); out.message = area.removeFromTop(message); }
    if (config.content != nullptr) { area.removeFromTop(16); out.content = area.removeFromTop(body); }
    for (size_t i = 0; i < config.inputs.size(); ++i)
    {
        area.removeFromTop(12);
        out.captions.push_back(captioned ? area.removeFromTop(captionHeight) : juce::Rectangle<int>());
        out.inputs.push_back(area.removeFromTop(rowHeight).withHeight(controlHeight));
    }
    area.removeFromTop(20);
    out.buttons = area.removeFromTop(rowHeight);
    return out;
}

juce::Rectangle<int> Dialog::box() const { return layout().box; }

void Dialog::setContentHeight(int h)
{
    if (h == config.contentHeight) return;
    config.contentHeight = h;
    resized();
    repaint();
}

Dialog* Dialog::containing(juce::Component* body)
{
    return body != nullptr ? body->findParentComponentOfClass<Dialog>() : nullptr;
}

void Dialog::resized()
{
    const auto frame = layout();
    for (size_t i = 0; i < controls.size(); ++i) controls[i]->setBounds(frame.inputs[i]);
    if (config.content != nullptr) config.content->setBounds(frame.content);
    auto row = frame.buttons;
    for (auto it = buttons.rbegin(); it != buttons.rend(); ++it)
    {
        const auto wide = std::max(96, juce::roundToInt(juce::GlyphArrangement::getStringWidth(font(), it->button->getButtonText()))
            + 40);
        it->button->setBounds(row.removeFromRight(wide));
        row.removeFromRight(8);
    }
}

void Dialog::lookAndFeelChanged()
{
    for (auto& slot : buttons)
    {
        if (slot.isPrimary)
        {
            slot.button->setColour(juce::TextButton::buttonColourId, colours::peacock);
            slot.button->setColour(juce::TextButton::textColourOffId, foregroundFor(colours::peacock));
        }
        if (slot.isDanger)
        {
            slot.button->setColour(juce::TextButton::textColourOffId, colours::danger);
            slot.button->setColour(juce::TextButton::textColourOnId, colours::danger);
        }
    }
    juce::Component::lookAndFeelChanged();
}

void Dialog::paint(juce::Graphics& g)
{
    // The window stays visible behind, dimmed: the box is the only thing that answers.
    g.fillAll(colours::background.darker(0.4f).withAlpha(0.62f));
    const auto frame = layout();
    // The same corners as every panel of the UI.
    const auto corner = static_cast<float>(metrics::panelRadius);
    g.setColour(colours::panel);
    g.fillRoundedRectangle(frame.box.toFloat(), corner);
    g.setColour(colours::divider);
    g.drawRoundedRectangle(frame.box.toFloat().reduced(0.5f), corner, 1.0f);
    const auto head = headingText(config.heading);
    head.draw(g, frame.heading.withSizeKeepingCentre(frame.heading.getWidth(), laidOutHeight(head, frame.heading.getWidth())).toFloat());
    if (config.message.isNotEmpty())
    {
        juce::AttributedString text;
        text.append(config.message, font(messageSize), colours::secondary);
        text.setWordWrap(juce::AttributedString::byWord);
        text.draw(g, frame.message.toFloat());
    }
    g.setColour(colours::secondary);
    g.setFont(font(metrics::small));
    for (size_t i = 0; i < config.inputs.size(); ++i)
        if (!frame.captions[i].isEmpty()) g.drawText(config.inputs[i].label.toUpperCase(), frame.captions[i], juce::Justification::centredLeft, true);
}

void Dialog::mouseDown(const juce::MouseEvent& event)
{
    if (!box().contains(event.getPosition())) finish(cancelResult());
}

bool Dialog::keyPressed(const juce::KeyPress& key)
{
    if (key.getKeyCode() == juce::KeyPress::returnKey)
    {
        // A body can disable the primary button while its answer is not complete (D146).
        if (const auto* primary = button(primaryResult()); primary == nullptr || primary->isEnabled()) finish(primaryResult());
        return true;
    }
    if (key.getKeyCode() == juce::KeyPress::escapeKey) { finish(cancelResult()); return true; }
    return true; // modal while shown
}

void ScopedDialog::reset()
{
    if (auto* shown = dialog.getComponent()) shown->release();
    dialog = nullptr;
}
}
