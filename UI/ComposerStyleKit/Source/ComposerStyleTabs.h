#pragma once
#include "ComposerStyle.h"

namespace composer::style
{
// D111: the row of open projects between the title bar and the transport. The front tab takes the panel fill
// with a 2-pixel danger edge while recording; the others are flat text, `field` on hover, where
// the unsaved dot becomes a close glyph. Tabs share the width between 120 and 240 pixels; past that, a ▾
// lists every tab. "+" follows the last tab.
class ProjectTabRow final : public juce::Component
{
public:
    struct Tab
    {
        juce::String name, shortcut;
        bool modified = false, recording = false, loading = false;
        bool operator==(const Tab& o) const
        { return name == o.name && shortcut == o.shortcut && modified == o.modified && recording == o.recording && loading == o.loading; }
    };
    static constexpr int height = 30, tabHeight = 26, minimumWidth = 120, maximumWidth = 240, gap = 2, button = 28;

    ProjectTabRow();
    ~ProjectTabRow() override;
    // `locked`: the other tabs cannot be reached (a take is recording).
    void setTabs(std::vector<Tab>, int front, bool locked);
    std::function<void(int)> onSelect, onClose;
    std::function<void()> onNew;
    void setNewTooltip(const juce::String&);
    void paint(juce::Graphics&) override;
    void resized() override;
    // The tab's button, null while it is only in the overflow list.
    juce::Button* tabButton(int index) const;
    bool overflowing() const { return overflow->isVisible(); }

private:
    class TabButton;
    void showAll();
    std::vector<Tab> tabs;
    std::vector<std::unique_ptr<TabButton>> buttons;
    std::unique_ptr<juce::Button> add, overflow;
    int front = 0, first = 0;
    bool locked = false;
};
}
