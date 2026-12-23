#pragma once
#include "ComposerTheme.h"
#include "PluginList.h"
#include <functional>

namespace composer
{
// UI10.7: the one way to choose a plugin, opened directly beside the slot that asked (no menu step,
// no second pop-up). Its body is the Browser's plugin list: focused search, FAVOURITES, RECENT, then
// every plugin grouped by maker or category, one row per plugin with its formats, an optional leading
// "New rack" row. Return or double-click loads (one undo step, by the caller); Escape closes.
class PluginPicker final : public juce::Component
{
public:
    using Choose = std::function<void(const juce::PluginDescription&)>;

    PluginPicker(ProjectSession& session, const juce::String& title, juce::Array<juce::PluginDescription> plugins,
                 const juce::String& kind, const juce::String& note, const juce::String& confirm, Choose chosen)
        : list(session), kindName(kind), onChoose(std::move(chosen))
    {
        setTitle(title);
        heading.setText(title, juce::dontSendNotification);
        heading.setFont(style::font(13.0f).boldened());
        addAndMakeVisible(heading);
        context.setText(note, juce::dontSendNotification);
        context.setColour(juce::Label::textColourId, palette::secondary);
        context.setFont(style::font(style::metrics::small));
        context.setJustificationType(juce::Justification::centredRight);
        addAndMakeVisible(context);
        grouping.onSelect = [this](int i)
        {
            list.setGrouping(i == 0 ? PluginList::Grouping::maker : PluginList::Grouping::category);
            grouping.setSelected(i);
            updateCaption();
        };
        grouping.setSelected(0);
        addAndMakeVisible(grouping);
        caption.setColour(juce::Label::textColourId, palette::secondary);
        caption.setFont(style::font(style::metrics::small));
        caption.setJustificationType(juce::Justification::centredRight);
        addAndMakeVisible(caption);
        list.setShowRecent(true);
        list.setSource(plugins);
        list.onInsert = [this](const juce::PluginDescription& plugin) { choose(plugin); };
        list.onAction = [this] { close(); };
        list.onEscape = [this] { close(); };
        addAndMakeVisible(list);
        hint.setText("Return loads " + juce::String::fromUTF8("· double-click loads · Esc closes"), juce::dontSendNotification);
        hint.setColour(juce::Label::textColourId, palette::secondary);
        hint.setFont(style::font(style::metrics::small));
        addAndMakeVisible(hint);
        cancel.onClick = [this] { close(); };
        addAndMakeVisible(cancel);
        accept.setButtonText(confirm);
        accept.setColour(juce::TextButton::buttonColourId, palette::content);
        accept.onClick = [this] { if (!list.activateSelected()) close(); };
        addAndMakeVisible(accept);
        updateCaption();
        setSize(380, 560);
    }
    // A first row that runs an action instead of loading a plugin ("New rack").
    void setLeadingAction(const juce::String& label, const juce::String& actionCaption, std::function<void()> action)
    {
        list.setLeadingAction(label, actionCaption, std::move(action));
    }
    // Opens the picker in a call-out pointing at screenArea; returns it while it is shown.
    static juce::Component::SafePointer<juce::Component> launch(std::unique_ptr<PluginPicker> picker, juce::Rectangle<int> screenArea)
    {
        juce::Component::SafePointer<juce::Component> shown(picker.get());
        juce::CallOutBox::launchAsynchronously(std::move(picker), screenArea, nullptr);
        return shown;
    }
    // Beside the slot that asked; at the pointer when there is no such component.
    static juce::Rectangle<int> beside(const juce::Component* slot)
    {
        return slot != nullptr && slot->isShowing() ? slot->getScreenBounds() : atPointer();
    }
    static juce::Rectangle<int> atPointer()
    {
        return juce::Rectangle<int>(1, 1).withPosition(juce::Desktop::getInstance().getMousePosition());
    }
    void resized() override
    {
        auto area = getLocalBounds().reduced(12);
        auto top = area.removeFromTop(18);
        heading.setBounds(top.removeFromLeft(juce::jmin(top.getWidth(), 200)));
        context.setBounds(top);
        area.removeFromTop(8);
        auto row = area.removeFromTop(22);
        grouping.setBounds(row.removeFromLeft(150));
        caption.setBounds(row);
        area.removeFromTop(8);
        auto buttons = area.removeFromBottom(24);
        accept.setBounds(buttons.removeFromRight(76));
        buttons.removeFromRight(6);
        cancel.setBounds(buttons.removeFromRight(70));
        hint.setBounds(buttons);
        area.removeFromBottom(8);
        list.setBounds(area);
    }
    void visibilityChanged() override { if (isShowing()) list.focusSearch(); }
    int rows() const { return list.listedPlugins(); }
    PluginList& pluginList() { return list; }

private:
    void choose(const juce::PluginDescription& plugin)
    {
        // The call-out may delete this picker once dismissed: keep what the choice needs first.
        const auto chosen = onChoose;
        close();
        if (chosen) chosen(plugin);
    }
    void close()
    {
        if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
    }
    void updateCaption()
    {
        const int installed = list.installedPlugins();
        caption.setText(installed == 0 ? "No " + kindName.toLowerCase() + " discovered: Rescan looks for them"
                                       : kindName + juce::String::fromUTF8(" · ") + juce::String(installed) + " installed",
                        juce::dontSendNotification);
    }
    PluginList list;
    juce::String kindName;
    Choose onChoose;
    juce::Label heading, context, caption, hint;
    style::SegmentedControl grouping { { "Maker", "Category" } };
    juce::TextButton cancel { "Cancel" }, accept;
};
}
