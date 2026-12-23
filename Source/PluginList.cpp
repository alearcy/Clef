#include "PluginList.h"
#include <map>

namespace composer
{
namespace
{
const juce::Identifier dragPlugin { "composerPlugin" }, dragInstrument { "instrument" };
constexpr int indent = 10, starWidth = 14;

juce::Image dragChip(const juce::String& name)
{
    const auto font = style::font(12.0f);
    const int w = juce::roundToInt(juce::TextLayout::getStringWidth(font, name)) + 16;
    juce::Image image(juce::Image::ARGB, w, 22, true);
    juce::Graphics g(image);
    g.setColour(palette::field);
    g.fillRoundedRectangle(image.getBounds().toFloat(), 2.0f);
    g.setColour(palette::text);
    g.setFont(font);
    g.drawText(name, 8, 0, w - 16, 22, juce::Justification::centredLeft, false);
    return image;
}

juce::String makerOf(const juce::PluginDescription& plugin)
{
    return plugin.manufacturerName.trim().isNotEmpty() ? plugin.manufacturerName.trim() : juce::String("Unknown maker");
}
}

//==============================================================================
class PluginList::List final : public juce::Component
{
public:
    explicit List(PluginList& owner) : browser(owner)
    {
        setTitle("Installed plugins");
        setWantsKeyboardFocus(true);
    }
    void paint(juce::Graphics& g) override
    {
        const bool searching = browser.search.getText().trim().isNotEmpty();
        for (int i = 0; i < static_cast<int>(browser.list.size()); ++i)
        {
            const auto& row = browser.list[static_cast<size_t>(i)];
            const auto area = browser.rowBounds(i);
            if (!g.getClipBounds().intersects(area)) continue;
            if (row.kind == Row::Kind::heading)
            {
                g.setColour(palette::secondary);
                g.setFont(style::font(11.0f));
                g.drawText(row.name, area.withTrimmedLeft(indent), juce::Justification::bottomLeft, false);
                continue;
            }
            if (i == browser.hovered && i != browser.selected)
            {
                g.setColour(palette::field);
                g.fillRect(area);
            }
            if (i == browser.selected)
            {
                g.setColour(palette::accent.withAlpha(0.8f));
                g.drawRect(area.toFloat().reduced(0.75f), 1.5f);
            }
            auto text = area.withTrimmedLeft(row.kind == Row::Kind::maker || row.kind == Row::Kind::action || searching ? indent
                                             : row.group == "favourites" || row.group == "recent" ? 22 : 30)
                            .withTrimmedRight(indent);
            if (row.kind == Row::Kind::action)
            {
                // "New rack": an accent plus, the label, and what it does as the caption.
                const auto plus = text.removeFromLeft(starWidth).toFloat().withSizeKeepingCentre(10, 10);
                g.setColour(palette::accent);
                g.drawLine(plus.getCentreX(), plus.getY(), plus.getCentreX(), plus.getBottom(), 1.5f);
                g.drawLine(plus.getX(), plus.getCentreY(), plus.getRight(), plus.getCentreY(), 1.5f);
                g.setFont(style::font(style::metrics::small));
                g.setColour(palette::secondary);
                const int captionWidth = juce::roundToInt(juce::TextLayout::getStringWidth(style::font(style::metrics::small), browser.actionCaption)) + 6;
                g.drawText(browser.actionCaption, text.removeFromRight(captionWidth), juce::Justification::centredRight, false);
                g.setColour(palette::text);
                g.setFont(style::font(12.0f));
                g.drawText(row.name, text, juce::Justification::centredLeft, true);
                continue;
            }
            if (row.kind == Row::Kind::maker)
            {
                style::drawDisclosure(g, text.removeFromLeft(18).toFloat(), browser.foldedMakers.count(row.group + "/" + row.name) == 0, palette::text);
                g.setColour(palette::secondary);
                g.setFont(style::font(style::metrics::small));
                g.drawText(juce::String(row.count), text.removeFromRight(24), juce::Justification::centredRight, false);
                g.setColour(palette::text);
                g.setFont(style::font(12.0f).boldened());
                g.drawText(row.name, text, juce::Justification::centredLeft, true);
                continue;
            }
            // The star shows on a favourite, and on hover or selection so it can be set.
            const auto star = text.removeFromLeft(starWidth);
            if (row.favourite || i == browser.hovered || i == browser.selected)
            {
                g.setColour(row.favourite ? style::colours::solo : palette::disabled);
                g.setFont(style::font(11.0f));
                g.drawText(row.favourite ? juce::String::fromUTF8("★") : juce::String::fromUTF8("☆"), star, juce::Justification::centredLeft, false);
            }
            // D88: a quarantined plugin stays listed but is marked, so it is clear why it will not load.
            const bool quarantined = row.kind == Row::Kind::plugin
                && browser.session.quarantineReason(row.plugin.createIdentifierString()).isNotEmpty();
            const auto caption = (quarantined ? juce::String::fromUTF8("Quarantined · ") : juce::String()) + browser.captionFor(row);
            g.setFont(style::font(style::metrics::small));
            g.setColour(quarantined ? style::colours::solo : palette::secondary);
            const int captionWidth = juce::roundToInt(juce::TextLayout::getStringWidth(style::font(style::metrics::small), caption)) + 6;
            g.drawText(caption, text.removeFromRight(captionWidth), juce::Justification::centredRight, false);
            g.setColour(quarantined ? palette::disabled : palette::text);
            g.setFont(style::font(12.0f));
            g.drawText(row.name, text, juce::Justification::centredLeft, true);
        }
        if (browser.installed == 0)
        {
            g.setColour(palette::secondary);
            g.setFont(style::font(11.0f));
            g.drawFittedText("No VST3 or Audio Unit plugins found yet: Rescan looks for them.",
                             browser.rowBounds(static_cast<int>(browser.list.size())).withHeight(36).reduced(indent, 0), juce::Justification::topLeft, 2);
        }
    }
    void mouseMove(const juce::MouseEvent& event) override { hover(browser.rowAt(event.getPosition())); }
    void mouseExit(const juce::MouseEvent&) override { hover(-1); }
    void mouseDown(const juce::MouseEvent& event) override
    {
        grabKeyboardFocus();
        dragging = false;
        const int index = browser.rowAt(event.getPosition());
        if (index < 0) { browser.selectRow(-1); return; }
        const auto& row = browser.list[static_cast<size_t>(index)];
        if (row.kind == Row::Kind::heading) return;
        browser.selectRow(index);
        // UI10.7: another installed format of the plugin loads from the row's context menu.
        if (event.mods.isPopupMenu() && row.kind == Row::Kind::plugin && row.formats.size() > 1)
        {
            juce::PopupMenu menu;
            menu.setLookAndFeel(&getLookAndFeel());
            for (size_t i = 1; i < row.formats.size(); ++i)
                menu.addItem(static_cast<int>(i), "Load as " + formatName(row.formats[i]));
            juce::Component::SafePointer<List> safe(this);
            const auto formats = row.formats;
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(),
                [safe, formats](int id)
                {
                    // Id 0 means the menu was dismissed: nothing loads.
                    if (!safe || id < 1 || id >= static_cast<int>(formats.size())) return;
                    safe->browser.session.noteRecentPlugin(formats[static_cast<size_t>(id)]);
                    if (safe->browser.onInsert) safe->browser.onInsert(formats[static_cast<size_t>(id)]);
                });
            return;
        }
        if (row.kind == Row::Kind::action) return;
        if (row.kind == Row::Kind::maker)
        {
            const auto key = row.group + "/" + row.name;
            if (browser.foldedMakers.count(key)) browser.foldedMakers.erase(key);
            else browser.foldedMakers.insert(key);
            browser.rebuildRows();
            return;
        }
        const bool searching = browser.search.getText().trim().isNotEmpty();
        const int starLeft = searching ? indent : row.group == "favourites" || row.group == "recent" ? 22 : 30;
        if (event.x >= starLeft && event.x < starLeft + starWidth) browser.toggleFavourite(index);
    }
    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (dragging || event.getDistanceFromDragStart() < 5) return;
        const int index = browser.rowAt(event.getMouseDownPosition());
        if (index < 0 || browser.list[static_cast<size_t>(index)].kind != Row::Kind::plugin) return;
        const auto& plugin = browser.list[static_cast<size_t>(index)].plugin;
        if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this))
        {
            dragging = true;
            container->startDragging(dragDescription(plugin), this, juce::ScaledImage(dragChip(plugin.name)), false);
        }
    }
    void mouseDoubleClick(const juce::MouseEvent& event) override
    {
        const int index = browser.rowAt(event.getPosition());
        if (index >= 0 && browser.list[static_cast<size_t>(index)].kind != Row::Kind::heading
            && browser.list[static_cast<size_t>(index)].kind != Row::Kind::maker) browser.insertRow(index);
    }
    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::downKey) { browser.stepSelection(1); return true; }
        if (key == juce::KeyPress::upKey) { browser.stepSelection(-1); return true; }
        if (key == juce::KeyPress::returnKey && browser.selected >= 0) { browser.insertRow(browser.selected); return true; }
        return false;
    }
private:
    void hover(int index)
    {
        if (browser.hovered == index) return;
        browser.hovered = index;
        repaint();
    }
    PluginList& browser;
    bool dragging = false;
};

//==============================================================================
PluginList::PluginList(ProjectSession& owner) : session(owner)
{
    setTitle("Plugins");
    body = std::make_unique<List>(*this);
    scroller.setViewedComponent(body.get(), false);
    scroller.setScrollBarsShown(true, false);
    scroller.setScrollBarThickness(8);
    addAndMakeVisible(scroller);
    search.setTitle("Search plugins by name or maker");
    search.setTextToShowWhenEmpty("Name or maker", palette::secondary);
    search.setIndents(22, 4);
    search.onTextChange = [this] { rebuildRows(); };
    search.onStep = [this](int direction) { stepSelection(direction); };
    search.onEscapeKey = [this]
    {
        if (search.getText().isEmpty() && onEscape) { onEscape(); return; }
        search.clear();
        rebuildRows();
    };
    // Return in the search loads the selected (while searching, the first) row.
    search.onReturnKey = [this] { activateSelected(); };
    addAndMakeVisible(search);
    rescanButton.setTitle("Rescan plugins");
    rescanButton.onClick = [this] { if (onRescan) onRescan(); };
    addAndMakeVisible(rescanButton);
    rescan();
}

PluginList::~PluginList() = default;

juce::var PluginList::dragDescription(const juce::PluginDescription& plugin)
{
    auto* object = new juce::DynamicObject();
    if (auto xml = plugin.createXml()) object->setProperty(dragPlugin, xml->toString());
    object->setProperty(dragInstrument, plugin.isInstrument);
    return juce::var(object);
}

std::optional<juce::PluginDescription> PluginList::pluginFor(const juce::var& description)
{
    const auto xml = juce::parseXML(description[dragPlugin].toString());
    juce::PluginDescription plugin;
    if (xml == nullptr || !plugin.loadFromXml(*xml)) return {};
    return plugin;
}

juce::String PluginList::formatName(const juce::PluginDescription& plugin)
{
    return plugin.pluginFormatName == "AudioUnit" ? juce::String("AU") : plugin.pluginFormatName;
}

void PluginList::rescan() { rebuildRows(); }

void PluginList::setSearch(const juce::String& text)
{
    search.setText(text, false);
    rebuildRows();
}

juce::String PluginList::categoryOf(const juce::PluginDescription& plugin)
{
    // VST3 reports "Fx|Reverb", Audio Units "Effect": the first word that is not the kind names it.
    for (auto token : juce::StringArray::fromTokens(plugin.category, "|", {}))
    {
        token = token.trim();
        if (token.isNotEmpty() && !token.equalsIgnoreCase("Fx") && !token.equalsIgnoreCase("Instrument")
            && !token.equalsIgnoreCase("Effect") && !token.equalsIgnoreCase("Synth")) return token;
    }
    return "Other";
}

juce::String PluginList::captionFor(const Row& row) const
{
    juce::StringArray formats;
    for (const auto& format : row.formats) formats.addIfNotAlreadyThere(formatName(format));
    if (formats.isEmpty()) formats.add(formatName(row.plugin));
    const auto dot = juce::String::fromUTF8(" · ");
    const bool searching = search.getText().trim().isNotEmpty();
    const bool makerShown = !searching && groupBy == Grouping::maker && row.group != "favourites" && row.group != "recent";
    return (makerShown ? juce::String() : makerOf(row.plugin) + dot) + formats.joinIntoString(dot);
}

void PluginList::setSource(const juce::Array<juce::PluginDescription>& plugins) { source = plugins; rebuildRows(); }
void PluginList::setGrouping(Grouping grouping) { groupBy = grouping; rebuildRows(); }
void PluginList::setShowRecent(bool shown) { showRecent = shown; rebuildRows(); }
void PluginList::setLeadingAction(const juce::String& label, const juce::String& caption, std::function<void()> action)
{
    actionLabel = label; actionCaption = caption; leadingAction = std::move(action);
    rebuildRows();
}

int PluginList::listedPlugins() const
{
    return static_cast<int>(std::count_if(list.begin(), list.end(), [](const Row& r) { return r.kind == Row::Kind::plugin; }));
}

bool PluginList::activateSelected()
{
    if (!juce::isPositiveAndBelow(selected, static_cast<int>(list.size()))) return false;
    const auto kind = list[static_cast<size_t>(selected)].kind;
    if (kind != Row::Kind::plugin && kind != Row::Kind::action) return false;
    insertRow(selected);
    return true;
}

void PluginList::rebuildRows()
{
    const auto previous = juce::isPositiveAndBelow(selected, static_cast<int>(list.size())) ? list[static_cast<size_t>(selected)] : Row {};
    list.clear();
    juce::Array<juce::PluginDescription> everything;
    if (source) everything = *source;
    else { everything = session.instruments(); everything.addArray(session.effects()); }
    installed = everything.size();
    const auto favourites = session.favouritePlugins();
    const auto recent = showRecent ? session.recentPlugins() : juce::StringArray();
    const auto preferred = session.preferredPluginFormat();
    const auto query = search.getText().trim();
    const auto keyOf = [this](const juce::PluginDescription& p) { return groupBy == Grouping::maker ? makerOf(p) : categoryOf(p); };

    // One entry per plugin: its formats merged, the preferred one first (the row loads it).
    struct Entry { juce::PluginDescription plugin; std::vector<juce::PluginDescription> formats; };
    std::vector<Entry> all;
    std::map<juce::String, size_t> byIdentity;
    for (const auto& plugin : everything)
    {
        const auto identity = (makerOf(plugin) + "|" + plugin.name + "|" + (plugin.isInstrument ? "i" : "e")).toLowerCase();
        const auto found = byIdentity.find(identity);
        if (found == byIdentity.end()) { byIdentity[identity] = all.size(); all.push_back({ plugin, { plugin } }); continue; }
        auto& entry = all[found->second];
        entry.formats.push_back(plugin);
        if (plugin.pluginFormatName == preferred) entry.plugin = plugin;
    }
    for (auto& entry : all)
        std::stable_sort(entry.formats.begin(), entry.formats.end(), [&entry](const auto& a, const auto& b)
        { return a.createIdentifierString() == entry.plugin.createIdentifierString() && b.createIdentifierString() != entry.plugin.createIdentifierString(); });
    const auto isFavourite = [&](const Entry& e)
    { return std::any_of(e.formats.begin(), e.formats.end(), [&](const auto& f) { return favourites.contains(f.createIdentifierString()); }); };
    const auto rowOf = [&](const Entry& e, const juce::String& group)
    {
        Row row { Row::Kind::plugin, e.plugin.name, group, e.plugin, isFavourite(e) };
        row.formats = e.formats;
        return row;
    };
    const auto byName = [](const Entry& a, const Entry& b) { return a.plugin.name.compareIgnoreCase(b.plugin.name) < 0; };
    const bool actionMatches = leadingAction && (query.isEmpty() || actionLabel.containsIgnoreCase(query));
    if (actionMatches) list.push_back({ Row::Kind::action, actionLabel, "action" });
    if (query.isNotEmpty())
    {
        // Flat: favourites first, then names starting with the query, then the other matches.
        std::vector<Entry> matches;
        for (const auto& e : all)
            if (e.plugin.name.containsIgnoreCase(query) || makerOf(e.plugin).containsIgnoreCase(query) || categoryOf(e.plugin).containsIgnoreCase(query))
                matches.push_back(e);
        std::stable_sort(matches.begin(), matches.end(), [&](const Entry& a, const Entry& b)
        {
            const auto rank = [&](const Entry& e) { return (isFavourite(e) ? 0 : 2) + (e.plugin.name.startsWithIgnoreCase(query) ? 0 : 1); };
            return rank(a) != rank(b) ? rank(a) < rank(b) : a.plugin.name.compareIgnoreCase(b.plugin.name) < 0;
        });
        for (const auto& e : matches) list.push_back(rowOf(e, "search"));
    }
    else
    {
        std::vector<Entry> favoured;
        for (const auto& e : all) if (isFavourite(e)) favoured.push_back(e);
        if (!favoured.empty())
        {
            list.push_back({ Row::Kind::heading, "FAVOURITES" });
            std::sort(favoured.begin(), favoured.end(), byName);
            for (const auto& e : favoured) list.push_back(rowOf(e, "favourites"));
        }
        if (!recent.isEmpty())
        {
            std::vector<Entry> lately;
            for (const auto& id : recent)
                for (const auto& e : all)
                    if (std::any_of(e.formats.begin(), e.formats.end(), [&id](const auto& f) { return f.createIdentifierString() == id; })
                        && std::none_of(lately.begin(), lately.end(), [&e](const Entry& l) { return l.plugin.createIdentifierString() == e.plugin.createIdentifierString(); }))
                        lately.push_back(e);
            if (!lately.empty())
            {
                list.push_back({ Row::Kind::heading, "RECENT" });
                for (const auto& e : lately) list.push_back(rowOf(e, "recent"));
            }
        }
        for (const bool instrument : { true, false })
        {
            const juce::String group = instrument ? "instruments" : "effects";
            std::vector<Entry> kind;
            for (const auto& e : all) if (e.plugin.isInstrument == instrument) kind.push_back(e);
            if (kind.empty()) continue;
            std::sort(kind.begin(), kind.end(), [&](const Entry& a, const Entry& b)
            {
                const int k = keyOf(a.plugin).compareIgnoreCase(keyOf(b.plugin));
                return k != 0 ? k < 0 : a.plugin.name.compareIgnoreCase(b.plugin.name) < 0;
            });
            list.push_back({ Row::Kind::heading, instrument ? "INSTRUMENTS" : "EFFECTS" });
            for (size_t i = 0; i < kind.size();)
            {
                const auto key = keyOf(kind[i].plugin);
                size_t end = i;
                while (end < kind.size() && keyOf(kind[end].plugin) == key) ++end;
                list.push_back({ Row::Kind::maker, key, group, {}, false, static_cast<int>(end - i) });
                if (!foldedMakers.count(group + "/" + key))
                    for (size_t j = i; j < end; ++j) list.push_back(rowOf(kind[j], group));
                i = end;
            }
        }
    }
    selected = -1;
    for (int i = 0; i < static_cast<int>(list.size()); ++i)
    {
        const auto& row = list[static_cast<size_t>(i)];
        if (row.kind == previous.kind && row.name == previous.name && row.group == previous.group
            && row.plugin.createIdentifierString() == previous.plugin.createIdentifierString()) selected = i;
    }
    // Typing selects the best match, so Return loads it.
    if (query.isNotEmpty() && (selected < 0 || list[static_cast<size_t>(selected)].kind != Row::Kind::plugin))
        for (int i = 0; i < static_cast<int>(list.size()); ++i)
            if (list[static_cast<size_t>(i)].kind == Row::Kind::plugin) { selected = i; break; }
    resized();
    if (body) body->repaint();
    repaint();
}

juce::Rectangle<int> PluginList::rowBounds(int index) const
{
    int y = 0;
    for (int i = 0; i < index && i < static_cast<int>(list.size()); ++i) y += list[static_cast<size_t>(i)].kind == Row::Kind::heading ? rowHeight + 6 : rowHeight;
    const int h = index < static_cast<int>(list.size()) && list[static_cast<size_t>(index)].kind == Row::Kind::heading ? rowHeight + 6 : rowHeight;
    return { 0, y, body ? body->getWidth() : getWidth(), h };
}

int PluginList::rowAt(juce::Point<int> point) const
{
    for (int i = 0; i < static_cast<int>(list.size()); ++i)
        if (rowBounds(i).contains(point)) return i;
    return -1;
}

void PluginList::stepSelection(int direction)
{
    const int count = static_cast<int>(list.size());
    for (int i = selected + direction; i >= 0 && i < count; i += direction)
        if (list[static_cast<size_t>(i)].kind != Row::Kind::heading) { selectRow(i); return; }
}
void PluginList::selectRow(int index)
{
    selected = juce::isPositiveAndBelow(index, static_cast<int>(list.size())) ? index : -1;
    if (selected >= 0) scroller.setViewPosition(0, std::clamp(scroller.getViewPositionY(), rowBounds(selected).getBottom() - scroller.getHeight(), rowBounds(selected).getY()));
    if (body) body->repaint();
}

void PluginList::insertRow(int index)
{
    if (!juce::isPositiveAndBelow(index, static_cast<int>(list.size()))) return;
    const auto row = list[static_cast<size_t>(index)];
    if (row.kind == Row::Kind::action)
    {
        if (leadingAction) leadingAction();
        if (onAction) onAction();
        return;
    }
    if (row.kind != Row::Kind::plugin) return;
    session.noteRecentPlugin(row.plugin);
    if (onInsert) onInsert(row.plugin);
}

void PluginList::toggleFavourite(int index)
{
    if (!juce::isPositiveAndBelow(index, static_cast<int>(list.size()))) return;
    const auto row = list[static_cast<size_t>(index)];
    if (row.kind != Row::Kind::plugin) return;
    // A favourite covers the plugin in every format it is installed in.
    if (row.favourite) for (const auto& format : row.formats) session.setFavouritePlugin(format, false);
    else session.setFavouritePlugin(row.plugin, true);
    rebuildRows();
}

void PluginList::paint(juce::Graphics& g)
{
    g.setColour(palette::secondary);
    g.setFont(style::font(style::metrics::small));
    g.drawText(juce::String(installed) + (installed == 1 ? " plugin" : " plugins"),
               10, getHeight() - footerHeight, getWidth() - 20, footerHeight - 4, juce::Justification::centredLeft, true);
}

void PluginList::paintOverChildren(juce::Graphics& g)
{
    const auto glass = juce::Rectangle<float>(12.0f, 12.0f).withPosition(search.getX() + 7.0f, search.getY() + (searchHeight - 12) * 0.5f);
    g.setColour(palette::secondary);
    g.drawEllipse(glass.withSize(8.0f, 8.0f), 1.3f);
    g.drawLine(glass.getX() + 7.0f, glass.getY() + 7.0f, glass.getRight(), glass.getBottom(), 1.3f);
}

void PluginList::resized()
{
    rescanButton.setBounds(getWidth() - 8 - 60, 0, 60, searchHeight);
    search.setBounds(8, 0, std::max(0, rescanButton.getX() - 6 - 8), searchHeight);
    const int top = searchHeight + 8;
    scroller.setBounds(0, top, getWidth(), std::max(0, getHeight() - top - footerHeight));
    int total = 0;
    for (const auto& row : list) total += row.kind == Row::Kind::heading ? rowHeight + 6 : rowHeight;
    if (body) body->setSize(scroller.getMaximumVisibleWidth(), std::max(total + 40, scroller.getHeight()));
}

// A scan finished elsewhere shows when the pointer comes back, or the segment opens again.
void PluginList::mouseEnter(const juce::MouseEvent&) { rescan(); }
void PluginList::visibilityChanged() { if (isShowing()) rescan(); }
}
