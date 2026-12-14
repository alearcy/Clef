#include "ComposerStyleTabs.h"

namespace composer::style
{
namespace
{
struct GlyphButton final : juce::Button
{
    GlyphButton(const juce::String& title, Icon i) : juce::Button(title), icon(i)
    {
        setTitle(title);
        setMouseClickGrabsKeyboardFocus(false);
    }
    void paintButton(juce::Graphics& g, bool over, bool) override
    {
        if (over && isEnabled())
        {
            g.setColour(colours::field);
            g.fillRoundedRectangle(getLocalBounds().toFloat(), 4.0f);
        }
        drawIcon(g, icon, getLocalBounds().toFloat().withSizeKeepingCentre(12.0f, 12.0f),
                 !isEnabled() ? colours::disabled : over ? colours::text : colours::secondary);
        if (showsFocusRing(*this))
        {
            g.setColour(colours::accent);
            g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 4.0f, 1.0f);
        }
    }
    Icon icon;
};
}

class ProjectTabRow::TabButton final : public juce::Button
{
public:
    TabButton() : juce::Button("project tab")
    {
        setMouseClickGrabsKeyboardFocus(false);
        addChildComponent(close);
        // The tab repaints and shows its close glyph while the pointer is over it or the glyph.
        close.addMouseListener(this, false);
    }
    void update(const Tab& t, bool isFront, bool isLocked)
    {
        tab = t;
        front = isFront;
        locked = isLocked;
        setTitle(t.name + (t.modified ? ", unsaved changes" : "") + (isFront ? ", front project" : ""));
        setTooltip(t.name);
        close.setTitle("Close " + t.name);
        setEnabled(front || !locked);
        showClose();
        repaint();
    }
    void paintButton(juce::Graphics& g, bool over, bool) override
    {
        auto area = getLocalBounds().toFloat();
        const bool hovered = (over || isMouseOver(true)) && isEnabled() && !front;
        if (front || hovered)
        {
            juce::Path body;
            if (front)
                body.addRoundedRectangle(area.getX(), area.getY(), area.getWidth(), area.getHeight(),
                                         metrics::panelRadius, metrics::panelRadius, true, true, false, false);
            else
                body.addRoundedRectangle(area.reduced(0, 2), metrics::controlRadius);
            g.setColour(front ? colours::panel : colours::field);
            g.fillPath(body);
        }
        if (front && tab.recording)
        {
            g.setColour(colours::danger);
            g.fillRect(area.withHeight(2.0f).reduced(metrics::panelRadius, 0.0f));
        }
        auto text = getLocalBounds().withTrimmedLeft(12).withTrimmedRight(8);
        const auto trailing = text.removeFromRight(16);
        text.removeFromRight(8);
        g.setColour(!isEnabled() ? colours::disabled : front || hovered ? colours::text : colours::secondary);
        g.setFont(front ? font(13.0f).boldened() : font(13.0f));
        g.drawText(tab.name, text, juce::Justification::centredLeft, true);
        if (tab.loading)
        {
            g.setColour(colours::peacock);
            g.fillRoundedRectangle(trailing.toFloat().withSizeKeepingCentre(16.0f, 3.0f), 1.5f);
        }
        else if (close.isVisible()) {}
        else if (tab.recording || tab.modified)
        {
            g.setColour(tab.recording ? colours::danger : colours::secondary);
            g.fillEllipse(trailing.toFloat().withSizeKeepingCentre(8.0f, 8.0f));
        }
        else if (!front && tab.shortcut.length() <= 3)
        {
            g.setColour(colours::disabled);
            g.setFont(font(11.0f));
            g.drawText(tab.shortcut, trailing.expanded(8, 0).withTrimmedLeft(0), juce::Justification::centredRight, false);
        }
        if (showsFocusRing(*this))
        {
            g.setColour(colours::accent);
            g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 4.0f, 1.0f);
        }
    }
    void resized() override { close.setBounds(getWidth() - 24, (getHeight() - 16) / 2, 16, 16); }
    // The close glyph's events arrive here too: only the tab's own presses select it.
    void mouseDown(const juce::MouseEvent& e) override { if (e.eventComponent == this) Button::mouseDown(e); }
    void mouseDrag(const juce::MouseEvent& e) override { if (e.eventComponent == this) Button::mouseDrag(e); }
    void mouseUp(const juce::MouseEvent& e) override { if (e.eventComponent == this) Button::mouseUp(e); }
    void mouseEnter(const juce::MouseEvent& e) override { Button::mouseEnter(e); showClose(); repaint(); }
    void mouseExit(const juce::MouseEvent& e) override { Button::mouseExit(e); showClose(); repaint(); }
    void showClose() { close.setVisible(isMouseOver(true) && !tab.recording && !tab.loading && (front || !locked)); }
    Tab tab;
    bool front = false, locked = false;
    GlyphButton close { "Close tab", Icon::close };
};

ProjectTabRow::ProjectTabRow()
    : add(std::make_unique<GlyphButton>("New project", Icon::plus)),
      overflow(std::make_unique<GlyphButton>("All open projects", Icon::chevronDown))
{
    setTitle("Open projects");
    addAndMakeVisible(*add);
    addChildComponent(*overflow);
    add->onClick = [this] { if (onNew) onNew(); };
    overflow->onClick = [this] { showAll(); };
}

ProjectTabRow::~ProjectTabRow() = default;

void ProjectTabRow::setNewTooltip(const juce::String& text) { add->setTooltip(text); }

juce::Button* ProjectTabRow::tabButton(int index) const
{
    return juce::isPositiveAndBelow(index, static_cast<int>(buttons.size())) && buttons[(size_t) index]->isVisible()
        ? buttons[(size_t) index].get() : nullptr;
}

void ProjectTabRow::setTabs(std::vector<Tab> next, int nextFront, bool nextLocked)
{
    if (next == tabs && nextFront == front && nextLocked == locked) return;
    const bool layout = next.size() != tabs.size() || nextFront != front;
    tabs = std::move(next);
    front = nextFront;
    locked = nextLocked;
    while (buttons.size() > tabs.size()) buttons.pop_back();
    while (buttons.size() < tabs.size())
    {
        const auto index = static_cast<int>(buttons.size());
        auto created = std::make_unique<TabButton>();
        created->onClick = [this, index] { if (onSelect) onSelect(index); };
        created->close.onClick = [this, index] { if (onClose) onClose(index); };
        addChildComponent(*created);
        buttons.push_back(std::move(created));
    }
    for (size_t i = 0; i < tabs.size(); ++i) buttons[i]->update(tabs[i], static_cast<int>(i) == front, locked);
    add->setEnabled(!locked);
    if (layout) { resized(); repaint(); }
}

void ProjectTabRow::resized()
{
    auto area = getLocalBounds().reduced(metrics::workspacePadding, 0);
    const int count = static_cast<int>(buttons.size());
    if (count == 0) { add->setBounds(area.getX(), height - tabHeight, button, tabHeight); return; }
    const int room = area.getWidth() - button - 4;
    const bool crowded = count * (minimumWidth + gap) > room;
    overflow->setVisible(crowded);
    const int shown = crowded ? juce::jmax(1, (room - button) / (minimumWidth + gap)) : count;
    const int width = crowded ? minimumWidth : juce::jlimit(minimumWidth, maximumWidth, room / count - gap);
    // The front tab always stays among the shown ones.
    first = juce::jlimit(0, juce::jmax(0, count - shown), juce::jlimit(front - shown + 1, juce::jmax(front - shown + 1, front), first));
    int x = area.getX();
    for (int i = 0; i < count; ++i)
    {
        auto& tab = *buttons[(size_t) i];
        const bool visible = i >= first && i < first + shown;
        tab.setVisible(visible);
        if (!visible) continue;
        // The front tab stands the full row high and joins the transport; the others sit lower.
        const int top = i == front ? 0 : height - tabHeight;
        tab.setBounds(x, top, width, height - top);
        x += width + gap;
    }
    add->setBounds(x + 4 - gap, height - tabHeight, button, tabHeight);
    overflow->setBounds(area.getRight() - button, height - tabHeight, button, tabHeight);
}

void ProjectTabRow::paint(juce::Graphics& g)
{
    g.fillAll(colours::background);
   #if JUCE_MAC
    if (const auto* active = tabButton(front))
    {
        // Concave shoulders flow into the bar. The first tab shares its left edge.
        const float y = (float) getHeight(), r = metrics::panelRadius;
        const auto shoulder = [&](float x, float side)
        {
            juce::Path join;
            join.startNewSubPath(x, y - r);
            join.quadraticTo(x, y, x + side * r, y);
            join.lineTo(x, y);
            join.closeSubPath();
            g.setColour(colours::panel);
            g.fillPath(join);
        };
        if (active->getX() > metrics::workspacePadding) shoulder((float) active->getX(), -1);
        shoulder((float) active->getRight(), 1);
    }
   #endif
}

void ProjectTabRow::showAll()
{
    juce::PopupMenu menu;
    for (size_t i = 0; i < tabs.size(); ++i)
        menu.addItem(static_cast<int>(i) + 1, tabs[i].name + (tabs[i].modified ? juce::String::fromUTF8(" \xe2\x80\xa2") : juce::String()),
                     !locked || static_cast<int>(i) == front, static_cast<int>(i) == front);
    juce::Component::SafePointer<ProjectTabRow> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(overflow.get()),
                       [safe](int id) { if (safe && id > 0 && safe->onSelect) safe->onSelect(id - 1); });
}
}
