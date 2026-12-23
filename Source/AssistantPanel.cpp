#include "AssistantPanel.h"

namespace composer
{
namespace
{
juce::String utf8(const char* text) { return juce::String::fromUTF8(text); }
int textHeight(const juce::String& text, float fontHeight, int width)
{
    juce::AttributedString string;
    string.append(text, style::font(fontHeight), palette::text);
    juce::TextLayout layout;
    layout.createLayout(string, static_cast<float>(width));
    return juce::roundToInt(std::ceil(layout.getHeight()));
}
void drawWrapped(juce::Graphics& g, const juce::String& text, float fontHeight, juce::Colour colour, juce::Rectangle<int> area)
{
    juce::AttributedString string;
    string.append(text, style::font(fontHeight), colour);
    string.draw(g, area.toFloat());
}
}

int AssistantPanel::Conversation::layout(juce::Graphics* g, int width)
{
    using Kind = assistant::Entry::Kind;
    using Status = assistant::Entry::Status;
    const int inset = 8, inner = width - inset * 2;
    int y = 8;
    juce::String client;
    if (g != nullptr) rows.clear();
    const auto& entries = chat.transcript();
    for (size_t i = 0; i < entries.size(); ++i)
    {
        const auto& entry = entries[i];
        if (entry.kind == Kind::call && entry.client != client && entry.client.isNotEmpty())
        {
            if (g != nullptr)
            {
                g->setColour(palette::accent);
                g->fillEllipse(static_cast<float>(inset), static_cast<float>(y + 9), 6.0f, 6.0f);
                g->setColour(palette::text);
                g->setFont(style::font(11.0f));
                g->drawText(entry.client, inset + 12, y + 4, inner - 12, 16, juce::Justification::centredLeft);
            }
            y += 22;
        }
        client = entry.client;
        if (entry.kind == Kind::user)
        {
            const int textWidth = inner * 86 / 100 - 20;
            const int height = textHeight(entry.text, 13.0f, textWidth) + 16;
            if (g != nullptr)
            {
                const juce::Rectangle<int> bubble(width - inset - textWidth - 20, y, textWidth + 20, height);
                g->setColour(style::colours::field);
                g->fillRoundedRectangle(bubble.toFloat(), 2.0f);
                drawWrapped(*g, entry.text, 13.0f, palette::text, bubble.reduced(10, 8));
            }
            y += height + 12;
        }
        else if (entry.kind == Kind::call)
        {
            const juce::Rectangle<int> row(inset, y, inner, 22);
            if (g != nullptr)
            {
                rows.emplace_back(row, i);
                if (entry.open) { g->setColour(style::colours::field); g->fillRoundedRectangle(row.toFloat(), 2.0f); }
                const bool failed = entry.status == Status::failed;
                g->setFont(style::font(12.0f));
                g->setColour(failed ? palette::danger : palette::accent);
                if (entry.open) style::drawDisclosure(*g, juce::Rectangle<int>(row.getX() + 2, row.getY(), 18, row.getHeight()).toFloat(), true, failed ? palette::danger : palette::accent, 14.0f);
                else g->drawText(utf8(failed ? "\xe2\x9c\x95" : entry.status == Status::running ? "\xe2\x97\x8f" : "\xe2\x9c\x93"),
                            row.getX() + 4, row.getY(), 14, row.getHeight(), juce::Justification::centredLeft);
                const int titleWidth = juce::roundToInt(juce::GlyphArrangement::getStringWidth(style::font(12.0f), entry.text)) + 4;
                g->setColour(palette::text);
                g->drawText(entry.text, row.getX() + 22, row.getY(), titleWidth, row.getHeight(), juce::Justification::centredLeft);
                g->setFont(style::font(11.0f));
                g->setColour(failed ? palette::danger : palette::secondary);
                g->drawText(entry.summary, row.withTrimmedLeft(30 + titleWidth).withTrimmedRight(4), juce::Justification::centredRight, true);
            }
            y += 24;
            if (entry.open)
            {
                const auto detail = entry.detail + (entry.undoName.isNotEmpty() ? "\nUndo: " + utf8("\xe2\x80\x9c") + entry.undoName + utf8("\xe2\x80\x9d") : juce::String());
                const int height = juce::jmin(220, textHeight(detail, 11.0f, inner - 36) + 12);
                if (g != nullptr)
                {
                    const juce::Rectangle<int> box(inset + 20, y, inner - 20, height);
                    g->setColour(palette::surface);
                    g->fillRoundedRectangle(box.toFloat(), 2.0f);
                    juce::Graphics::ScopedSaveState state(*g);
                    g->reduceClipRegion(box);
                    drawWrapped(*g, detail, 11.0f, palette::secondary, box.reduced(8, 6));
                }
                y += height + 4;
            }
        }
        else
        {
            const int height = textHeight(entry.text, 13.0f, inner);
            if (g != nullptr)
                drawWrapped(*g, entry.text, 13.0f, entry.kind == Kind::error ? palette::danger
                            : entry.kind == Kind::note ? palette::secondary : palette::text, { inset, y, inner, height });
            y += height + 12;
        }
    }
    return y + 8;
}
void AssistantPanel::Conversation::mouseUp(const juce::MouseEvent& event)
{
    for (const auto& [area, index] : rows)
        if (area.contains(event.getPosition())) { chat.toggle(index); return; }
}

AssistantPanel::AssistantPanel(assistant::Assistant& a) : chat(a), conversation(a)
{
    setTitle("Assistant");
    title.setText("Assistant", juce::dontSendNotification);
    title.setFont(style::font(13.0f).boldened());
    empty.setJustificationType(juce::Justification::centred);
    empty.setColour(juce::Label::textColourId, palette::secondary);
    caption.setColour(juce::Label::textColourId, palette::secondary);
    caption.setFont(style::font(style::metrics::small));
    caption.setMinimumHorizontalScale(1.0f);
    model.setTitle("Assistant model");
    fresh.setTitle("New conversation");
    stop.setButtonText(utf8("\xe2\x96\xa0 Stop"));
    stop.setTitle("Stop the turn");
    stop.setColour(juce::TextButton::textColourOffId, palette::danger);
    input.setTitle("Message the assistant");
    input.setMultiLine(true, true);
    input.setReturnKeyStartsNewLine(false); // Return sends; Shift-Return makes a line
    input.setTextToShowWhenEmpty(utf8("Ask the assistant\xe2\x80\xa6"), palette::disabled);
    input.onReturnKey = [this]
    {
        if (juce::ModifierKeys::currentModifiers.isShiftDown()) { input.insertTextAtCaret("\n"); return; }
        if (chat.busy() || input.getText().trim().isEmpty()) return;
        const auto text = input.getText();
        input.clear();
        chat.send(text);
    };
    viewport.setViewedComponent(&conversation, false);
    viewport.setScrollBarsShown(true, false);
    viewport.setScrollBarThickness(8);
    for (auto* child : std::initializer_list<juce::Component*> { &title, &close, &model, &fresh, &viewport, &empty, &action, &retry, &input, &caption, &stop })
        addAndMakeVisible(child);
    close.onClick = [this] { if (onClose) onClose(); };
    model.onClick = [this] { if (onModelMenu) onModelMenu(model); };
    fresh.onClick = [this] { if (onNewConversation) onNewConversation(); };
    stop.onClick = [this] { if (onStop) onStop(); };
    retry.onClick = [this] { chat.retry(); };
    action.onClick = [this]
    {
        if (state == State::off && onTurnOn) onTurnOn();
        else if (state == State::noKey && onAddKey) onAddKey();
    };
}
void AssistantPanel::setState(State next, const juce::String& modelName, const juce::String& provider, const juce::String& effort)
{
    state = next;
    providerName = provider;
    const auto suffix = effort.isNotEmpty() ? utf8(" \xc2\xb7 ") + effort : juce::String();
    model.setButtonText("Model: " + provider + utf8(" \xc2\xb7 ") + modelName + suffix + utf8(" \xe2\x96\xbe"));
    caption.setText("Only tool results are sent to " + provider + ". Each step is one undo.", juce::dontSendNotification);
    refresh();
}
void AssistantPanel::refresh()
{
    // MCP calls are listed even while the chat is off or has no key.
    const bool listing = !chat.transcript().empty();
    const bool ready = state == State::ready;
    empty.setText(state == State::off ? "The Assistant is off.\nNothing is sent anywhere."
                                      : "Add an API key to start.\nAnthropic or an OpenAI-compatible server.", juce::dontSendNotification);
    action.setButtonText(state == State::off ? "Turn on" : utf8("Add key\xe2\x80\xa6"));
    empty.setVisible(!ready && !listing);
    action.setVisible(!ready);
    model.setVisible(ready || listing);
    fresh.setVisible(ready || listing);
    model.setEnabled(!chat.busy());
    fresh.setEnabled(!chat.busy());
    input.setEnabled(ready);
    caption.setVisible(ready);
    stop.setVisible(ready && chat.busy());
    retry.setVisible(ready && chat.canRetry());
    resized();
    conversation.repaint();
    if (!chat.transcript().empty()) viewport.setViewPositionProportionately(0.0, 1.0);
}
void AssistantPanel::paint(juce::Graphics& g)
{
    g.fillAll(palette::surface);
    g.setColour(style::colours::canvas);
    g.fillRoundedRectangle(well.toFloat(), 2.0f);
}
void AssistantPanel::resized()
{
    auto area = getLocalBounds();
    auto header = area.removeFromTop(34).reduced(12, 6);
    close.setBounds(header.removeFromRight(28).withSizeKeepingCentre(28, 28)); // the editor's and mixer's close
    title.setBounds(header);
    auto row = area.removeFromTop(34).reduced(12, 0).withTrimmedBottom(10);
    fresh.setBounds(row.removeFromRight(28));
    row.removeFromRight(6);
    model.setBounds(row);
    auto bottom = area.removeFromBottom(state == State::ready ? 118 : 44).reduced(12, 8);
    if (state == State::ready)
    {
        auto status = bottom.removeFromBottom(24);
        stop.setBounds(status.removeFromRight(70));
        caption.setBounds(status.withTrimmedRight(6));
        bottom.removeFromBottom(6);
        input.setBounds(bottom);
        if (retry.isVisible()) retry.setBounds(area.removeFromBottom(28).reduced(12, 3).removeFromRight(70));
    }
    else
    {
        input.setBounds({});
        action.setBounds(bottom.withSizeKeepingCentre(110, 24));
    }
    // With nothing listed the button sits under the words, in the middle of the well.
    const auto body = area.reduced(6, 0);
    well = body;
    const bool listing = !chat.transcript().empty();
    empty.setBounds(listing ? juce::Rectangle<int>() : body);
    if (!listing && state != State::ready)
    {
        empty.setBounds(body.withHeight(body.getHeight() / 2 + 20).withTrimmedTop(body.getHeight() / 2 - 40));
        action.setBounds(body.getCentreX() - 55, body.getCentreY() + 28, 110, 24);
    }
    viewport.setBounds(listing ? body : juce::Rectangle<int>());
    const int inner = std::max(0, body.getWidth() - viewport.getScrollBarThickness());
    conversation.setSize(inner, std::max(body.getHeight(), conversation.layout(nullptr, inner)));
}

AssistantQuestion::AssistantQuestion(ToolLayer::Question q, std::function<void(bool, juce::File)> answered)
    : question(std::move(q)), done(std::move(answered))
{
    setTitle(question.heading);
    setWantsKeyboardFocus(true);
    allowButton.setButtonText(question.destructive ? (question.heading.startsWith("Delete") ? "Delete" : "Continue") : "Allow");
    if (question.destructive) allowButton.setColour(juce::TextButton::textColourOffId, palette::danger);
    else allowButton.setColour(juce::TextButton::buttonColourId, style::colours::peacock);
    for (auto* button : { &refuseButton, &allowButton }) addAndMakeVisible(button);
    if (question.canChangeFolder) addAndMakeVisible(changeButton);
    refuseButton.onClick = [this] { answer(false); };
    allowButton.onClick = [this] { answer(true); };
    changeButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser>("Render into", folder == juce::File() ? question.path : folder);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                             [safe = juce::Component::SafePointer<AssistantQuestion>(this)](const juce::FileChooser& picked)
        {
            if (safe && picked.getResult() != juce::File()) { safe->folder = picked.getResult(); safe->repaint(); }
        });
    };
}
void AssistantQuestion::answer(bool allowed)
{
    if (auto reply = std::exchange(done, nullptr)) reply(allowed, folder);
}
juce::Rectangle<int> AssistantQuestion::box() const { return getLocalBounds().withSizeKeepingCentre(460, 240); }
void AssistantQuestion::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colours::black.withAlpha(0.5f));
    auto area = box();
    g.setColour(palette::surface);
    g.fillRoundedRectangle(area.toFloat(), 4.0f);
    g.setColour(palette::divider);
    g.drawRoundedRectangle(area.toFloat(), 4.0f, 1.0f);
    area.reduce(22, 20);
    g.setColour(palette::secondary);
    g.setFont(style::font(11.0f));
    g.drawText(question.source, area.removeFromTop(16), juce::Justification::centredLeft);
    area.removeFromTop(8);
    g.setColour(palette::text);
    g.setFont(style::font(style::metrics::heading).boldened());
    g.drawFittedText(question.heading, area.removeFromTop(22), juce::Justification::centredLeft, 1);
    area.removeFromTop(8);
    drawWrapped(g, question.body, 13.0f, palette::text, area.removeFromTop(52));
    const auto path = folder == juce::File() ? question.path : folder;
    if (path != juce::File())
    {
        g.setColour(palette::secondary);
        g.setFont(style::font(11.0f));
        g.drawText("It will write", area.removeFromTop(16), juce::Justification::centredLeft);
        auto field = area.removeFromTop(26).withTrimmedRight(question.canChangeFolder ? 90 : 0);
        g.setColour(style::colours::field);
        g.fillRoundedRectangle(field.toFloat(), 2.0f);
        g.setColour(palette::text);
        g.drawText(path.getFullPathName(), field.reduced(8, 0), juce::Justification::centredLeft, true);
        area.removeFromTop(6);
    }
    g.setColour(palette::secondary);
    g.setFont(style::font(11.0f));
    g.drawFittedText(question.destructive ? utf8("Refusing keeps everything as it is and tells the client.")
                                          : utf8("Refusing tells the client; nothing is written."),
                     area.removeFromTop(16), juce::Justification::centredLeft, 1);
}
void AssistantQuestion::resized()
{
    auto area = box().reduced(22, 20);
    auto buttons = area.removeFromBottom(26);
    allowButton.setBounds(buttons.removeFromRight(86));
    buttons.removeFromRight(8);
    refuseButton.setBounds(buttons.removeFromRight(86));
    changeButton.setBounds(area.getRight() - 82, area.getY() + 16 + 8 + 22 + 8 + 52 + 16, 82, 26);
}
bool AssistantQuestion::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey) answer(false);
    return true; // the window behind takes no keys while the question is up
}
}
