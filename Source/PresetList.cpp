#include "PresetList.h"

namespace composer
{
namespace
{
const juce::Identifier dragKind { "composerRackPreset" }, dragTrack { "composerTrackPreset" },
    dragName { "name" }, dragPath { "path" }, dragInstrument { "instrument" };
constexpr int indent = 10;

juce::Image dragChip(const juce::String& name, const juce::String& caption)
{
    const auto font = style::font(12.0f).boldened();
    const auto small = style::font(style::metrics::small);
    const int textWidth = juce::roundToInt(juce::TextLayout::getStringWidth(font, name));
    const int captionWidth = caption.isEmpty() ? 0 : juce::roundToInt(juce::TextLayout::getStringWidth(small, caption)) + 6;
    const int w = textWidth + captionWidth + 16;
    juce::Image image(juce::Image::ARGB, w, 22, true);
    juce::Graphics g(image);
    g.setColour(palette::field);
    g.fillRoundedRectangle(image.getBounds().toFloat(), 2.0f);
    g.setColour(palette::text);
    g.setFont(font);
    g.drawText(name, 8, 0, textWidth, 22, juce::Justification::centredLeft, false);
    g.setColour(palette::secondary);
    g.setFont(small);
    g.drawText(caption, 8 + textWidth + 6, 0, captionWidth, 22, juce::Justification::centredLeft, false);
    return image;
}
}

//==============================================================================
class PresetList::List final : public juce::Component
{
public:
    explicit List(PresetList& owner) : browser(owner)
    {
        setTitle(owner.kind == Library::racks ? "Rack presets" : "Track presets");
        setWantsKeyboardFocus(true);
    }
    void paint(juce::Graphics& g) override
    {
        const auto& rows = browser.list;
        const bool searching = browser.search.getText().trim().isNotEmpty();
        for (int i = 0; i < static_cast<int>(rows.size()); ++i)
        {
            const auto& row = rows[static_cast<size_t>(i)];
            const auto area = browser.rowBounds(i);
            if (!g.getClipBounds().intersects(area)) continue;
            if (row.kind != Row::Kind::heading && i == browser.hovered && i != browser.selected)
            {
                g.setColour(palette::field);
                g.fillRect(area);
            }
            if (i == browser.selected || i == browser.dropRow)
            {
                g.setColour(palette::accent.withAlpha(0.8f));
                g.drawRect(area.toFloat().reduced(0.75f), 1.5f);
            }
            g.setFont(style::font(row.kind == Row::Kind::heading ? 11.0f : 12.0f));
            if (row.kind == Row::Kind::heading)
            {
                g.setColour(palette::secondary);
                g.drawText(row.name, area.withTrimmedLeft(indent), juce::Justification::bottomLeft, false);
                if (row.category == "+") // My Racks, My Tracks: new category
                {
                    g.setColour(palette::text);
                    g.setFont(style::font(13.0f));
                    g.drawText("+", area.withTrimmedLeft(area.getWidth() - indent - 12).withTrimmedRight(indent), juce::Justification::centredRight, false);
                }
                continue;
            }
            auto text = area.withTrimmedLeft(row.kind == Row::Kind::category ? indent : searching ? indent : row.kind == Row::Kind::templ ? 22 : 30)
                            .withTrimmedRight(indent);
            const auto caption = row.kind == Row::Kind::category ? juce::String(row.count)
                               : searching ? (row.kind == Row::Kind::templ ? juce::String("Template") : row.category)
                               : row.caption;
            if (row.kind == Row::Kind::category)
            {
                style::drawDisclosure(g, text.removeFromLeft(18).toFloat(), browser.foldedCategories.count(row.name) == 0, palette::text);
            }
            g.setFont(style::font(style::metrics::small));
            g.setColour(palette::secondary);
            const int captionWidth = juce::roundToInt(juce::TextLayout::getStringWidth(style::font(style::metrics::small), caption)) + 6;
            g.drawText(caption, text.removeFromRight(captionWidth), juce::Justification::centredRight, false);
            g.setFont(row.kind == Row::Kind::category ? style::font(12.0f).boldened() : style::font(12.0f));
            g.setColour(palette::text);
            g.drawText(row.name, text, juce::Justification::centredLeft, true);
        }
        const bool libraryEmpty = std::none_of(rows.begin(), rows.end(), [](const Row& row) { return row.kind == Row::Kind::category; });
        if (libraryEmpty && !searching)
        {
            g.setColour(palette::secondary);
            g.setFont(style::font(11.0f));
            g.drawFittedText(browser.kind == Library::racks ? juce::String::fromUTF8("Save a rack with its ⋯ menu: Save rack as preset…")
                                                            : juce::String::fromUTF8("Save a track from its context menu: Save track as preset…"),
                             browser.rowBounds(static_cast<int>(rows.size())).withHeight(36).reduced(indent, 0),
                             juce::Justification::topLeft, 2);
        }
    }
    void mouseMove(const juce::MouseEvent& event) override { hover(browser.rowAt(event.getPosition())); }
    void mouseExit(const juce::MouseEvent&) override { hover(-1); }
    void mouseDown(const juce::MouseEvent& event) override
    {
        grabKeyboardFocus();
        dragging = false;
        const int index = browser.rowAt(event.getPosition());
        if (event.mods.isPopupMenu()) { browser.selectRow(index); browser.showRowMenu(index); return; }
        if (index < 0) { browser.selectRow(-1); return; }
        const auto& row = browser.list[static_cast<size_t>(index)];
        if (row.kind == Row::Kind::heading)
        {
            if (row.category == "+" && event.x > getWidth() - indent - 20) browser.newCategory();
            return;
        }
        browser.selectRow(index);
        if (row.kind == Row::Kind::category)
        {
            if (browser.foldedCategories.count(row.name)) browser.foldedCategories.erase(row.name);
            else browser.foldedCategories.insert(row.name);
            browser.rebuildRows();
        }
    }
    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (dragging || event.getDistanceFromDragStart() < 5 || event.mods.isPopupMenu()) return;
        const int index = browser.rowAt(event.getMouseDownPosition());
        if (index < 0) return;
        const auto& row = browser.list[static_cast<size_t>(index)];
        if (row.kind != Row::Kind::templ && row.kind != Row::Kind::preset) return;
        if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this))
        {
            dragging = true;
            container->startDragging(browser.dragDescription(row), this, juce::ScaledImage(dragChip(row.name, row.caption)), false);
        }
    }
    void mouseDoubleClick(const juce::MouseEvent& event) override
    {
        const int index = browser.rowAt(event.getPosition());
        if (index >= 0 && browser.list[static_cast<size_t>(index)].kind != Row::Kind::category) browser.insertRow(index);
    }
    bool keyPressed(const juce::KeyPress& key) override
    {
        const int count = static_cast<int>(browser.list.size());
        const auto step = [&](int direction)
        {
            for (int i = browser.selected + direction; i >= 0 && i < count; i += direction)
                if (browser.list[static_cast<size_t>(i)].kind != Row::Kind::heading) { browser.selectRow(i); return; }
        };
        if (key == juce::KeyPress::downKey) { step(1); return true; }
        if (key == juce::KeyPress::upKey) { step(-1); return true; }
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
    PresetList& browser;
    bool dragging = false;
};

//==============================================================================
PresetList::PresetList(ProjectSession& owner, Library library) : session(owner), kind(library)
{
    setTitle(kind == Library::racks ? "Rack presets" : "Track presets");
    body = std::make_unique<List>(*this);
    scroller.setViewedComponent(body.get(), false);
    scroller.setScrollBarsShown(true, false);
    scroller.setScrollBarThickness(8);
    addAndMakeVisible(scroller);
    const auto hint = kind == Library::racks ? juce::String("Search rack presets") : juce::String("Search track presets");
    search.setTitle(hint);
    search.setTextToShowWhenEmpty(hint, palette::secondary);
    search.setIndents(22, 4);
    search.onTextChange = [this] { rebuildRows(); };
    search.onEscapeKey = [this] { search.clear(); rebuildRows(); };
    addAndMakeVisible(search);
    rescan();
}

PresetList::~PresetList() = default;

juce::File PresetList::root() const { return kind == Library::racks ? session.rackLibraryRoot() : session.trackLibraryRoot(); }
juce::String PresetList::extension() const { return kind == Library::racks ? presetLibrary::rackExtension : presetLibrary::trackExtension; }

juce::var PresetList::dragDescription(const Row& row) const
{
    auto* object = new juce::DynamicObject();
    if (kind == Library::racks) object->setProperty(dragKind, row.kind == Row::Kind::templ ? "template" : "file");
    else object->setProperty(dragTrack, "file");
    object->setProperty(dragName, row.name);
    object->setProperty(dragPath, row.file.getFullPathName());
    object->setProperty(dragInstrument, row.instrument);
    return juce::var(object);
}

bool PresetList::isPresetDrag(const juce::var& description)
{
    const auto kind = description[dragKind].toString();
    return kind == "template" || kind == "file";
}

bool PresetList::isTrackPresetDrag(const juce::var& description) { return description[dragTrack].toString() == "file"; }

bool PresetList::dragIsInstrument(const juce::var& description) { return static_cast<bool>(description[dragInstrument]); }

juce::ValueTree PresetList::presetFor(const juce::var& description, juce::String* name)
{
    if (name) *name = description[dragName].toString();
    if (isTrackPresetDrag(description)) return presetLibrary::load(juce::File(description[dragPath].toString()));
    const auto kind = description[dragKind].toString();
    if (kind == "template") return ProjectSession::rackTemplate(description[dragName].toString());
    if (kind == "file") return presetLibrary::load(juce::File(description[dragPath].toString()));
    return {};
}

void PresetList::rescan() { rebuildRows(); }

void PresetList::setSearch(const juce::String& text)
{
    search.setText(text, false); // the editor's own change message is asynchronous
    rebuildRows();
}

void PresetList::rebuildRows()
{
    const auto previous = juce::isPositiveAndBelow(selected, static_cast<int>(list.size())) ? list[static_cast<size_t>(selected)] : Row {};
    list.clear();
    const auto folder = root();
    const auto query = search.getText().trim();
    const auto matches = [&](const juce::String& name) { return query.isEmpty() || name.containsIgnoreCase(query); };
    if (kind == Library::racks)
    {
        if (query.isEmpty()) list.push_back({ Row::Kind::heading, "TEMPLATES" });
        for (const auto& name : ProjectSession::rackTemplates())
        {
            const bool instrument = ProjectSession::presetIsInstrument(ProjectSession::rackTemplate(name));
            if (matches(name)) list.push_back({ Row::Kind::templ, name, {}, {}, instrument, 0, instrument ? "Instrument" : "FX" });
        }
    }
    if (query.isEmpty()) list.push_back({ Row::Kind::heading, kind == Library::racks ? "MY RACKS" : "MY TRACKS", "+" });
    for (const auto& category : presetLibrary::categories(folder))
    {
        const auto presets = presetLibrary::presets(folder, category, extension());
        if (query.isEmpty()) list.push_back({ Row::Kind::category, category, category, folder.getChildFile(presetLibrary::legal(category)), false, static_cast<int>(presets.size()) });
        if (query.isEmpty() && foldedCategories.count(category)) continue;
        for (const auto& preset : presets)
            if (matches(preset.name))
                list.push_back({ Row::Kind::preset, preset.name, category, preset.file, preset.instrument, 0,
                                 kind == Library::tracks ? ProjectSession::trackPresetCaption(preset.kind, preset.count)
                                                         : preset.instrument ? juce::String("Instrument") : juce::String("FX") });
    }
    selected = -1;
    for (int i = 0; i < static_cast<int>(list.size()); ++i)
        if (list[static_cast<size_t>(i)].kind == previous.kind && list[static_cast<size_t>(i)].name == previous.name
            && list[static_cast<size_t>(i)].category == previous.category) selected = i;
    resized();
    if (body) body->repaint();
}

juce::Rectangle<int> PresetList::rowBounds(int index) const
{
    // Headings take extra air above them.
    int y = 0;
    for (int i = 0; i < index && i < static_cast<int>(list.size()); ++i) y += list[static_cast<size_t>(i)].kind == Row::Kind::heading ? rowHeight + 6 : rowHeight;
    const int h = index < static_cast<int>(list.size()) && list[static_cast<size_t>(index)].kind == Row::Kind::heading ? rowHeight + 6 : rowHeight;
    return { 0, y, body ? body->getWidth() : getWidth(), h };
}

int PresetList::rowAt(juce::Point<int> point) const
{
    for (int i = 0; i < static_cast<int>(list.size()); ++i)
        if (rowBounds(i).contains(point)) return i;
    return -1;
}

void PresetList::selectRow(int index)
{
    selected = juce::isPositiveAndBelow(index, static_cast<int>(list.size())) ? index : -1;
    if (selected >= 0) scroller.setViewPosition(0, std::clamp(scroller.getViewPositionY(), rowBounds(selected).getBottom() - scroller.getHeight(), rowBounds(selected).getY()));
    if (body) body->repaint();
}

void PresetList::insertRow(int index)
{
    if (!juce::isPositiveAndBelow(index, static_cast<int>(list.size()))) return;
    const auto& row = list[static_cast<size_t>(index)];
    if (row.kind != Row::Kind::templ && row.kind != Row::Kind::preset) return;
    juce::String name;
    const auto preset = presetFor(dragDescription(row), &name);
    const auto expected = kind == Library::racks ? ProjectSession::rackPresetType : ProjectSession::trackPresetType;
    if (!preset.hasType(expected))
    {
        result(juce::Result::fail(row.name + (kind == Library::racks ? " could not be read as a rack preset." : " could not be read as a track preset.")));
        return;
    }
    if (onInsert) onInsert(preset, name);
}

void PresetList::result(const juce::Result& outcome)
{
    if (onResult) onResult(outcome);
}

void PresetList::newCategory()
{
    const auto folder = root();
    juce::String name = "New category";
    for (int n = 2; folder.getChildFile(presetLibrary::legal(name)).exists(); ++n) name = "New category " + juce::String(n);
    const auto made = presetLibrary::newCategory(folder, name);
    if (made.failed()) { result(made); return; }
    search.clear();
    rebuildRows();
    for (int i = 0; i < static_cast<int>(list.size()); ++i)
        if (list[static_cast<size_t>(i)].kind == Row::Kind::category && list[static_cast<size_t>(i)].name == name) { selectRow(i); renameRow(i); }
}

void PresetList::renameRow(int index)
{
    if (!juce::isPositiveAndBelow(index, static_cast<int>(list.size()))) return;
    const auto& row = list[static_cast<size_t>(index)];
    if (row.kind != Row::Kind::category && row.kind != Row::Kind::preset) return;
    editing = index;
    editor = std::make_unique<juce::TextEditor>("Rename");
    editor->setTitle(row.kind == Row::Kind::category ? "Category name" : "Preset name");
    editor->setText(row.name, false);
    editor->selectAll();
    editor->onReturnKey = [this] { finishRename(true); };
    editor->onEscapeKey = [this] { finishRename(false); };
    editor->onFocusLost = [this] { finishRename(true); };
    body->addAndMakeVisible(*editor);
    editor->setBounds(rowBounds(index).withTrimmedLeft(row.kind == Row::Kind::category ? indent + 12 : 26).withTrimmedRight(indent).reduced(0, 1));
    editor->grabKeyboardFocus();
}

void PresetList::finishRename(bool commit)
{
    if (editor == nullptr) return;
    const auto text = editor->getText();
    const int index = editing;
    // Deleted on the next message: this runs inside the editor's own callbacks.
    juce::MessageManager::callAsync([old = std::shared_ptr<juce::TextEditor>(editor.release())] {});
    editing = -1;
    if (!commit || !juce::isPositiveAndBelow(index, static_cast<int>(list.size()))) { rebuildRows(); return; }
    const auto row = list[static_cast<size_t>(index)];
    const auto folder = root();
    if (text.trim() == row.name) { rebuildRows(); return; }
    const auto outcome = row.kind == Row::Kind::category ? presetLibrary::renameCategory(folder, row.name, text)
                                                         : presetLibrary::movePreset(row.file, folder, row.category, text);
    if (outcome.wasOk() && row.kind == Row::Kind::category && foldedCategories.erase(row.name)) foldedCategories.insert(text.trim());
    result(outcome);
    rebuildRows();
}

void PresetList::showRowMenu(int index)
{
    const bool valid = juce::isPositiveAndBelow(index, static_cast<int>(list.size()));
    const auto row = valid ? list[static_cast<size_t>(index)] : Row {};
    const auto folder = root();
    const auto target = trackName ? trackName() : juce::String();
    juce::PopupMenu menu, moveTo;
    const auto categories = presetLibrary::categories(folder);
    if (row.kind == Row::Kind::templ || row.kind == Row::Kind::preset)
    {
        if (kind == Library::racks) menu.addItem(1, "Insert on " + (target.isNotEmpty() ? target : juce::String("the selected track")), target.isNotEmpty());
        else menu.addItem(1, target.isNotEmpty() ? "Insert below " + target : juce::String("Insert"));
    }
    if (row.kind == Row::Kind::preset)
    {
        menu.addItem(2, "Rename");
        for (int i = 0; i < categories.size(); ++i) moveTo.addItem(100 + i, categories[i], categories[i] != row.category);
        menu.addSubMenu("Move to", moveTo, categories.size() > 1);
        menu.addItem(3, "Reveal in Finder");
        menu.addItem(4, "Move to Trash");
    }
    if (row.kind == Row::Kind::category)
    {
        menu.addItem(5, juce::String::fromUTF8("New category…"));
        menu.addItem(2, "Rename");
        menu.addItem(3, "Reveal in Finder");
        menu.addItem(4, juce::String::fromUTF8("Move to Trash…"));
    }
    if (!valid || row.kind == Row::Kind::heading) menu.addItem(5, juce::String::fromUTF8("New category…"));
    juce::Component::SafePointer<PresetList> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(body.get()).withMousePosition(),
        [safe, index, row, categories, folder](int choice)
        {
            if (safe == nullptr || choice == 0) return;
            if (choice == 1) safe->insertRow(index);
            else if (choice == 2) safe->renameRow(index);
            else if (choice == 3) row.file.revealToUser();
            else if (choice == 5) safe->newCategory();
            else if (choice >= 100)
            {
                safe->result(presetLibrary::movePreset(row.file, folder, categories[choice - 100], row.name));
                safe->rebuildRows();
            }
            else if (choice == 4 && row.kind == Row::Kind::category && row.count > 0)
            {
                safe->confirmation = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle("Move " + row.name + " to the Trash?")
                    .withMessage("Its " + juce::String(row.count) + (row.count == 1 ? " preset goes" : " presets go") + " to the Trash with it.")
                    .withAssociatedComponent(safe.getComponent()).withButton("Cancel", 0).withButton("Move to Trash", 1),
                    [safe, row](int answer)
                    {
                        if (safe == nullptr || answer != 1) return;
                        safe->result(presetLibrary::trash(row.file));
                        safe->rebuildRows();
                    });
            }
            else if (choice == 4)
            {
                safe->result(presetLibrary::trash(row.file));
                safe->rebuildRows();
            }
        });
}

void PresetList::paint(juce::Graphics& g)
{
    g.setColour(palette::secondary);
    g.setFont(style::font(style::metrics::small));
    g.drawText(root().getFullPathName().replace(juce::File::getSpecialLocation(juce::File::userHomeDirectory).getFullPathName(), "~"),
               10, getHeight() - footerHeight, getWidth() - 20, footerHeight - 4, juce::Justification::centredLeft, true);
}

void PresetList::paintOverChildren(juce::Graphics& g)
{
    // The magnifier inside the search field's indent, over the field's own fill.
    const auto glass = juce::Rectangle<float>(12.0f, 12.0f).withPosition(search.getX() + 7.0f, search.getY() + (searchHeight - 12) * 0.5f);
    g.setColour(palette::secondary);
    g.drawEllipse(glass.withSize(8.0f, 8.0f), 1.3f);
    g.drawLine(glass.getX() + 7.0f, glass.getY() + 7.0f, glass.getRight(), glass.getBottom(), 1.3f);
}

void PresetList::resized()
{
    search.setBounds(8, 0, std::max(0, getWidth() - 16), searchHeight);
    const int top = searchHeight + 8;
    scroller.setBounds(0, top, getWidth(), std::max(0, getHeight() - top - footerHeight));
    int total = 0;
    for (const auto& row : list) total += row.kind == Row::Kind::heading ? rowHeight + 6 : rowHeight;
    if (body) body->setSize(scroller.getMaximumVisibleWidth(), std::max(total + 40, scroller.getHeight()));
}

void PresetList::mouseEnter(const juce::MouseEvent&)
{
    // A file added or removed in the Finder shows when the pointer comes back to the panel.
    if (editor == nullptr) rescan();
}

bool PresetList::isInterestedInDragSource(const SourceDetails& details)
{
    // A preset of this library moves between its categories.
    return kind == Library::racks ? details.description[dragKind].toString() == "file" : isTrackPresetDrag(details.description);
}

void PresetList::itemDragMove(const SourceDetails& details)
{
    const int index = rowAt(body->getLocalPoint(this, details.localPosition));
    const int next = index >= 0 && list[static_cast<size_t>(index)].kind == Row::Kind::category ? index : -1;
    if (next != dropRow) { dropRow = next; body->repaint(); }
}

void PresetList::itemDragExit(const SourceDetails&)
{
    dropRow = -1;
    body->repaint();
}

void PresetList::itemDropped(const SourceDetails& details)
{
    const int index = dropRow;
    dropRow = -1;
    if (index < 0) { body->repaint(); return; }
    const juce::File file(details.description[dragPath].toString());
    const auto category = list[static_cast<size_t>(index)].name;
    if (presetLibrary::shown(file.getParentDirectory().getFileName()) != category)
        result(presetLibrary::movePreset(file, root(), category, presetLibrary::shown(file.getFileNameWithoutExtension())));
    rebuildRows();
}

//==============================================================================
void PresetSaver::open(juce::Component& host, Request request)
{
    const auto categories = presetLibrary::categories(request.root);
    auto choices = categories;
    choices.add(juce::String::fromUTF8("New category…"));
    juce::Component::SafePointer<juce::Component> safe(&host);
    dialog = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle(request.title).withMessage(request.message)
        .withAssociatedComponent(&host).withTextField("name", "Name", request.name).withChoice("category", "Category", choices, 0)
        .withButton("Save", 1).withButton("Cancel", 0),
        [this, safe, request, categories](const style::Dialog::Answer& answer)
        {
            if (safe == nullptr || answer.result != 1) return;
            const auto name = answer.text("name");
            const int index = answer.index("category");
            if (juce::isPositiveAndBelow(index, categories.size())) { write(*safe, request, categories[index], name); return; }
            // A new category is named first, then the preset goes in it.
            dialog = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle("New category")
                .withMessage("Name the category: a folder of the library.").withAssociatedComponent(safe.getComponent())
                .withTextField("category", "Category", {}).withButton("Save", 1).withButton("Cancel", 0),
                [this, safe, request, name](const style::Dialog::Answer& confirmed)
                {
                    if (safe == nullptr || confirmed.result != 1) return;
                    write(*safe, request, confirmed.text("category"), name);
                });
        });
}

void PresetSaver::write(juce::Component& host, const Request& request, const juce::String& category, const juce::String& name)
{
    juce::Component::SafePointer<juce::Component> safe(&host);
    const auto save = [this, safe, request, category](const juce::String& as)
    {
        if (safe == nullptr) return;
        const auto result = presetLibrary::save(request.root, category, as, request.make(), request.extension);
        if (result.failed() && onResult) onResult(result);
        if (result.wasOk() && onSaved) onSaved();
    };
    const auto file = presetLibrary::fileFor(request.root, category, name, request.extension);
    if (!file.existsAsFile() || presetLibrary::legal(name).isEmpty()) { save(name); return; }
    const auto other = presetLibrary::freeName(request.root, category, name, request.extension);
    asking = true;
    question = style::Dialog::showScopedAsync(style::Dialog::Options()
        .withTitle(juce::String::fromUTF8("“") + name.trim() + juce::String::fromUTF8("” already exists in ") + category.trim())
        .withMessage(juce::String::fromUTF8("Keep both saves “") + other + juce::String::fromUTF8("”. Overwrite moves the old file to the Trash."))
        .withAssociatedComponent(&host).withButton("Cancel", 0).withButton("Overwrite", 1).withButton("Keep both", 2),
        [this, safe, save, file, name, other](int answer)
        {
            if (safe == nullptr) return;
            asking = false;
            if (answer == 2) save(other);
            if (answer != 1) return;
            if (const auto trashed = presetLibrary::trash(file); trashed.failed()) { if (onResult) onResult(trashed); return; }
            save(name);
        });
}
}
