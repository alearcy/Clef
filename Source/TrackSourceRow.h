#pragma once
#include "ProjectSession.h"
#include "ComposerTheme.h"
#include <ComposerStyle.h>

// D127 board 2: one eligible source in an audio track's In menu. The tick and name link or unlink it; a linked
// source also has its Post / Pre tap and On chips. One change per opening, like the menu's other rows.
namespace composer
{
class TrackSourceRow final : public juce::PopupMenu::CustomComponent
{
public:
    enum class Action { link, post, pre, toggle };
    TrackSourceRow(ProjectSession::SidechainSource s, std::function<void(Action)> chosen)
        : juce::PopupMenu::CustomComponent(false), source(std::move(s)), onAction(std::move(chosen)) { setTitle(source.name); }

    void getIdealSize(int& idealWidth, int& idealHeight) override { idealWidth = 300; idealHeight = 24; }
    void paint(juce::Graphics& g) override
    {
        if (isMouseOver(true) && source.available) g.fillAll(palette::field);
        g.setFont(style::font());
        g.setColour(source.available || source.linked ? palette::text : palette::secondary.withAlpha(0.6f));
        if (source.linked) g.drawText(juce::String::fromUTF8("\xe2\x9c\x93"), 8, 0, 14, getHeight(), juce::Justification::centredLeft, false);
        const auto name = source.available || source.linked ? source.name : source.name + " (would loop)";
        g.drawText(name, 26, 0, (source.linked ? chip(Action::post).getX() : getWidth()) - 32, getHeight(), juce::Justification::centredLeft, true);
        if (!source.linked) return;
        const auto draw = [&](Action action, const juce::String& text, bool on)
        {
            const auto area = chip(action).toFloat();
            g.setColour(on ? palette::content : palette::divider);
            if (on) g.fillRoundedRectangle(area, 8.0f); else g.drawRoundedRectangle(area.reduced(0.5f), 8.0f, 1.0f);
            g.setColour(on ? palette::background : palette::secondary);
            g.setFont(style::font(11.0f));
            g.drawText(text, area, juce::Justification::centred, false);
        };
        draw(Action::post, "Post", !source.preFader);
        draw(Action::pre, "Pre", source.preFader);
        draw(Action::toggle, source.enabled ? "On" : "Off", source.enabled);
    }
    void mouseUp(const juce::MouseEvent& event) override
    {
        if (!getLocalBounds().contains(event.getPosition())) return;
        auto action = Action::link;
        for (const auto candidate : { Action::post, Action::pre, Action::toggle })
            if (source.linked && chip(candidate).contains(event.getPosition())) action = candidate;
        choose(action);
    }
    void choose(Action action)
    {
        if (!source.linked && !source.available) return;
        const auto chosen = onAction;
        juce::PopupMenu::dismissAllActiveMenus();
        if (chosen) chosen(action);
    }

private:
    juce::Rectangle<int> chip(Action action) const
    {
        const int index = action == Action::post ? 0 : action == Action::pre ? 1 : 2;
        return { getWidth() - 3 * 44 - 6 + index * 44, 4, 38, getHeight() - 8 };
    }
    ProjectSession::SidechainSource source;
    std::function<void(Action)> onAction;
};
}
