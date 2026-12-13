#include "Commands.h"
#include "PianoRoll.h"

namespace composer
{
Commands::Commands(juce::File settingsFile) : file(std::move(settingsFile))
{
    manager.setFirstCommandTarget(this);
}
Commands::~Commands()
{
    manager.getKeyMappings()->removeChangeListener(this);
    // Flush edits even if the asynchronous change notification has not run before closing.
    const auto xml = manager.getKeyMappings()->createXml(true);
    if (xml && savedMappings.isNotEmpty() && xml->toString() != savedMappings) saveMappings();
    manager.setFirstCommandTarget(nullptr);
}
void Commands::initialise(std::vector<Entry> list)
{
    entries = std::move(list);
    manager.registerAllCommandsForTarget(this);
    reload();
}
void Commands::reload()
{
    auto& mappings = *manager.getKeyMappings();
    mappings.removeChangeListener(this);
    mappings.resetToDefaultMappings();
    if (file.existsAsFile())
    {
        const auto xml = juce::parseXML(file);
        if (!xml || !mappings.restoreFromXml(*xml))
        {
            mappings.resetToDefaultMappings();
            if (onError) onError("Could not read keyboard shortcuts. Using defaults; the saved file has not been changed.");
        }
    }
    savedMappings = mappings.createXml(true)->toString();
    mappings.addChangeListener(this);
}
const Commands::Entry* Commands::find(int id) const
{
    for (const auto& entry : entries) if (entry.id == id) return &entry;
    return nullptr;
}
bool Commands::enabled(int id) const
{
    if (suspended && suspended() && !(runsWhileSuspended && runsWhileSuspended(id))) return false;
    const auto* entry = find(id);
    return entry && (!entry->enabled || entry->enabled());
}
void Commands::getAllCommands(juce::Array<juce::CommandID>& ids)
{
    for (const auto& entry : entries) ids.add(entry.id);
}
void Commands::getCommandInfo(juce::CommandID id, juce::ApplicationCommandInfo& info)
{
    if (const auto* entry = find(id))
    {
        info.setInfo(entry->name, entry->description, entry->category, 0);
        info.defaultKeypresses = entry->defaults;
        info.setActive(enabled(id));
    }
}
bool Commands::perform(const InvocationInfo& info)
{
    const auto* entry = find(info.commandID);
    if (!entry || !enabled(info.commandID)) return false;
    if (onBeforePerform) onBeforePerform(info.commandID);
    entry->run();
    return true;
}
bool Commands::invoke(int id) { return manager.invokeDirectly(id, false); }
bool Commands::dispatch(const juce::KeyPress& key)
{
    // D48: one key may serve several surfaces (W/H fit both); the command enabled here runs.
    auto& mappings = *manager.getKeyMappings();
    for (const auto& entry : entries)
        if (mappings.containsMapping(entry.id, key) && enabled(entry.id)) return invoke(entry.id);
    return false;
}
juce::String Commands::shortcut(int id) const
{
    juce::StringArray descriptions;
    for (const auto& key : manager.getKeyMappings()->getKeyPressesAssignedToCommand(id))
        descriptions.add(key.getTextDescriptionWithIcons());
    return descriptions.joinIntoString(" / ");
}
std::vector<int> Commands::search(const juce::String& query) const
{
    const auto terms = juce::StringArray::fromTokens(query.toLowerCase().trim(), " \t", "");
    std::vector<int> result;
    for (const auto& entry : entries)
    {
        const auto text = (entry.name + " " + entry.category + " " + entry.description).toLowerCase();
        bool matches = true;
        for (const auto& term : terms) if (!text.contains(term)) { matches = false; break; }
        if (matches) result.push_back(entry.id);
    }
    std::stable_sort(result.begin(), result.end(), [&](int a, int b)
    {
        const auto score = [&](int id)
        {
            const auto& name = find(id)->name;
            return (name.equalsIgnoreCase(query.trim()) ? 4 : name.startsWithIgnoreCase(query.trim()) ? 2 : 0)
                + (enabled(id) ? 1 : 0);
        };
        return score(a) > score(b);
    });
    return result;
}
juce::Result Commands::saveMappings()
{
    if (file.getParentDirectory().createDirectory().failed())
        return juce::Result::fail("Cannot create the keyboard shortcut settings directory.");
    const auto xml = manager.getKeyMappings()->createXml(true);
    juce::TemporaryFile temporary(file);
    if (!xml || !xml->writeTo(temporary.getFile()) || !temporary.overwriteTargetFileWithTemporary())
        return juce::Result::fail("Cannot save keyboard shortcuts. Previous settings have been retained.");
    savedMappings = xml->toString();
    return juce::Result::ok();
}
void Commands::changeListenerCallback(juce::ChangeBroadcaster*)
{
    // Native mapping initialisation also posts a change message; never rewrite an unreadable file for that.
    const auto xml = manager.getKeyMappings()->createXml(true);
    if (xml && xml->toString() != savedMappings)
    {
        const auto result = saveMappings();
        if (result.failed() && onError) onError(result.getErrorMessage());
    }
    if (onMappingsChanged) onMappingsChanged();
}

CommandPalette::CommandPalette(Commands& registry) : commands(registry), results("Commands", this)
{
    setTitle("Command search");
    setFocusContainerType(juce::Component::FocusContainerType::keyboardFocusContainer);
    addAndMakeVisible(searchField);
    addAndMakeVisible(results);
    addAndMakeVisible(hint);
    searchField.setTitle("Search actions");
    searchField.setTextToShowWhenEmpty("Search actions...", palette::secondary);
    searchField.setFont(style::font(style::metrics::heading).boldened());
    searchField.addKeyListener(this);
    searchField.onTextChange = [this] { updateSearch(); };
    searchField.onReturnKey = [this] { chooseSelected(); };
    searchField.onEscapeKey = [this] { if (onDismiss) onDismiss(); };
    results.addKeyListener(this);
    results.setRowHeight(48);
    results.setWantsKeyboardFocus(false);
    results.setColour(juce::ListBox::outlineColourId, juce::Colours::transparentBlack);
    hint.setColour(juce::Label::textColourId, palette::secondary);
    hint.setFont(style::font(style::metrics::small));
    updateSearch();
}
CommandPalette::~CommandPalette() { results.setModel(nullptr); }
void CommandPalette::begin(juce::String context)
{
    contextName = std::move(context);
    searchField.clear();
    updateSearch();
    if (isShowing()) searchField.grabKeyboardFocus();
}
void CommandPalette::updateSearch()
{
    filtered = commands.search(searchField.getText());
    offered.clear();
    // Only a typed query lists per-command results: a channel has hundreds of plugin parameters.
    if (offers && searchField.getText().trim().isNotEmpty())
        for (auto& offer : offers(searchField.getText()))
            if (commands.enabled(offer.command))
            {
                if (offer.replaces) filtered.erase(std::remove(filtered.begin(), filtered.end(), offer.command), filtered.end());
                offered.push_back(std::move(offer));
            }
    results.updateContent();
    results.selectRow(filtered.empty() && offered.empty() ? -1 : 0);
    hint.setText(filtered.empty() && offered.empty() ? "No matching actions. Try another search."
        : contextName + "  |  Up / Down to select     Return to run     Esc to close", juce::dontSendNotification);
    repaint();
}
void CommandPalette::chooseSelected()
{
    const auto row = results.getSelectedRow();
    if (row >= static_cast<int>(filtered.size()) && row < getNumRows())
    {
        if (onChooseOffer) onChooseOffer(offered[static_cast<size_t>(row) - filtered.size()].run);
        return;
    }
    if (row < 0 || row >= static_cast<int>(filtered.size())) return;
    const auto id = filtered[static_cast<size_t>(row)];
    if (commands.enabled(id) && onChoose) onChoose(id);
}
bool CommandPalette::keyPressed(const juce::KeyPress& key, juce::Component*)
{
    if (key == juce::KeyPress(juce::KeyPress::escapeKey)) { if (onDismiss) onDismiss(); return true; }
    if (key.getKeyCode() == juce::KeyPress::tabKey)
    {
        if (searchField.isShowing()) searchField.grabKeyboardFocus();
        return true;
    }
    if (key == juce::KeyPress(juce::KeyPress::upKey) || key == juce::KeyPress(juce::KeyPress::downKey))
    {
        if (getNumRows() > 0) results.selectRow(juce::jlimit(0, getNumRows() - 1,
            results.getSelectedRow() + (key.getKeyCode() == juce::KeyPress::upKey ? -1 : 1)));
        return true;
    }
    return false;
}
void CommandPalette::resized()
{
    const int width = std::min(640, getWidth() - 48);
    panel = { (getWidth() - width) / 2, std::min(80, getHeight() / 8), width, std::min(480, getHeight() - 64) };
    searchField.setBounds(panel.reduced(16).removeFromTop(44));
    results.setBounds(panel.getX() + 16, panel.getY() + 72, width - 32, panel.getHeight() - 112);
    hint.setBounds(panel.getX() + 16, panel.getBottom() - 32, width - 32, 24);
}
void CommandPalette::paint(juce::Graphics& g)
{
    g.fillAll(palette::background.withAlpha(0.72f));
    g.setColour(palette::surface);
    g.fillRoundedRectangle(panel.toFloat(), 8);
    g.setColour(palette::accent);
    g.drawRoundedRectangle(panel.toFloat().reduced(0.5f), 8, 1);
}
void CommandPalette::paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (row >= static_cast<int>(filtered.size()) && row < getNumRows())
    {
        const auto& offer = offered[static_cast<size_t>(row) - filtered.size()];
        if (selected) { g.setColour(palette::content); g.fillRect(0, 0, width, height); }
        g.setColour(selected ? foregroundOn(palette::content) : palette::text);
        g.setFont(style::font(style::metrics::heading));
        g.drawText(offer.name, 12, 3, width - 24, 23, juce::Justification::centredLeft);
        g.setFont(style::font(style::metrics::small));
        if (const auto* entry = commands.find(offer.command))
            g.drawText(entry->category + juce::String::fromUTF8(" \xc2\xb7 ") + entry->name, 12, 26, width - 24, 17, juce::Justification::centredLeft);
        return;
    }
    if (row < 0 || row >= static_cast<int>(filtered.size())) return;
    const auto id = filtered[static_cast<size_t>(row)];
    const auto* entry = commands.find(id);
    const bool available = commands.enabled(id);
    if (selected) { g.setColour(palette::content); g.fillRect(0, 0, width, height); }
    const auto ink = selected ? foregroundOn(palette::content) : palette::text;
    g.setColour(ink.withAlpha(available ? 1.0f : 0.55f));
    g.setFont(style::font(style::metrics::heading));
    const int shortcutWidth = std::min(180, width / 3);
    g.drawText(entry->name, 12, 3, width - shortcutWidth - 24, 23, juce::Justification::centredLeft);
    g.setFont(style::font(style::metrics::small));
    g.drawText(entry->category + (available ? "" : " — unavailable in this context"), 12, 26, width - 24, 17,
               juce::Justification::centredLeft);
    g.drawText(commands.shortcut(id), width - shortcutWidth - 12, 3, shortcutWidth, 23, juce::Justification::centredRight);
}
void CommandPalette::mouseDown(const juce::MouseEvent& event)
{
    if (!panel.contains(event.getPosition()) && onDismiss) onDismiss();
}
}
