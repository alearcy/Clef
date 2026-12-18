#include "ProjectTabs.h"
#include "ProjectPackage.h"
#include "SessionRecovery.h"

namespace composer
{
ProjectTabs::ProjectTabs(const juce::File& settingsDirectory)
    : settings(settingsDirectory), engine(std::make_shared<EngineHost>(settingsDirectory))
{
    addAndMakeVisible(row);
    row.onSelect = [this](int index) { selectTab(index); };
    row.onClose = [this](int index)
    {
        // Closing asks about that project, so it comes to the front first.
        if (!juce::isPositiveAndBelow(index, tabCount())) return;
        selectTab(index);
        if (index == current) front().closeProject();
    };
    row.onNew = [this] { front().newProject(); };
    pages.push_back(std::make_unique<MainComponent>(engine, settings, this));
    mcp = front().mcp;
    addAndMakeVisible(front());
    front().onTitleChanged = [this, page = &front()](const auto& title) { if (page == &front() && onTitleChanged) onTitleChanged(title); };
    setSize(front().getWidth(), front().getHeight() + style::ProjectTabRow::height);
    updateRow();
    startTimerHz(10);
}

ProjectTabs::~ProjectTabs()
{
    stopTimer();
    question = {};
    // The front project goes last, so no project behind is brought forward by the teardown.
    for (int i = tabCount() - 1; i >= 0; --i)
        if (i != current) pages[(size_t) i].reset();
    pages.clear();
}

void ProjectTabs::resized()
{
    auto area = getLocalBounds();
   #if JUCE_MAC
    // Move the existing inset above the tabs, keeping the transport at the same window Y.
    area.removeFromTop(style::metrics::workspacePadding);
   #endif
    row.setBounds(area.removeFromTop(style::ProjectTabRow::height));
    for (auto& page : pages)
        if (page) page->setBounds(area);
}

MainComponent& ProjectTabs::addTab()
{
    style::motion::crossFade(*this, front().getBounds());
    front().setActive(false);
    pages.push_back(std::make_unique<MainComponent>(engine, settings, this));
    current = tabCount() - 1;
    auto& page = front();
    page.madeForNewProject = true;
    page.onTitleChanged = [this, p = &page](const auto& title) { if (p == &front() && onTitleChanged) onTitleChanged(title); };
    addAndMakeVisible(page);
    resized();
    page.setActive(true);
    updateRow();
    return page;
}

void ProjectTabs::showTab(int index)
{
    if (index == current) return;
    style::motion::crossFade(*this, front().getBounds()); // UI13: the projects cross-fade
    front().setActive(false);
    current = index;
    front().setActive(true);
    updateRow();
}

void ProjectTabs::selectTab(int index)
{
    if (!juce::isPositiveAndBelow(index, tabCount()) || index == current) return;
    if (!canSwitch()) { front().report("Finish what this project is doing before switching tabs.", true); return; }
    showTab(index);
}

void ProjectTabs::stepTab(int delta) { selectTab(((current + delta) % tabCount() + tabCount()) % tabCount()); }

MainComponent& ProjectTabs::tabForNewProject() { return front().isBlank() ? front() : addTab(); }

bool ProjectTabs::bringForward(const juce::File& file)
{
    for (int i = 0; i < tabCount(); ++i)
        if (pages[(size_t) i]->documentFile() == file)
        {
            selectTab(i);
            return true;
        }
    return false;
}

void ProjectTabs::closeTab(MainComponent& page, const juce::String& status)
{
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<ProjectTabs>(this),
                                     target = juce::Component::SafePointer<MainComponent>(&page), status]
    {
        if (safe && target) safe->removeTab(*target, status);
    });
}

void ProjectTabs::removeTab(MainComponent& page, const juce::String& status)
{
    if (tabCount() < 2) return;
    int index = 0;
    while (index < tabCount() && pages[(size_t) index].get() != &page) ++index;
    if (index == tabCount()) return;
    const bool wasFront = index == current;
    if (wasFront) page.setActive(false);
    pages.erase(pages.begin() + index);
    if (index < current || current == tabCount()) --current;
    if (wasFront) front().setActive(true);
    if (status.isNotEmpty()) front().report(status, true);
    updateRow();
}

bool ProjectTabs::reopenTabs()
{
    if (reopening || tabCount() != 1) return false;
    const auto stored = front().projectSession().openTabs();
    std::vector<juce::File> files;
    int wanted = 0;
    skipped.clear();
    for (int i = 0; i < static_cast<int>(stored.files.size()); ++i)
    {
        const auto& file = stored.files[(size_t) i];
        if (!projectPackage::exists(file)) { skipped.add(file.getFileName()); continue; }
        if (i == stored.front) wanted = static_cast<int>(files.size());
        files.push_back(file);
    }
    if (files.empty())
    {
        if (!skipped.isEmpty()) front().report("Not found: " + skipped.joinIntoString(", "), true);
        return false;
    }
    reopening = true;
    // D97: the crash guard covers the whole reopen.
    front().projectSession().markStartupLoad(files[(size_t) wanted]);
    for (int i = 1; i < static_cast<int>(files.size()); ++i) addTab();
    pending.clear();
    failed.clear();
    pending.push_back({ pages[(size_t) wanted].get(), files[(size_t) wanted] });
    for (int i = 0; i < static_cast<int>(files.size()); ++i)
        if (i != wanted) pending.push_back({ pages[(size_t) i].get(), files[(size_t) i] });
    showTab(wanted);
    reopenNext();
    return true;
}

void ProjectTabs::reopenNext()
{
    while (!pending.empty() && pending.front().first == nullptr) pending.erase(pending.begin());
    if (pending.empty())
    {
        reopening = false;
        front().projectSession().markStartupLoad({});
        for (auto& page : failed)
            if (page && tabCount() > 1) removeTab(*page, {});
        if (!skipped.isEmpty()) front().report("Not reopened: " + skipped.joinIntoString(", "), true);
        failed.clear();
        return;
    }
    const auto [page, file] = pending.front();
    pending.erase(pending.begin());
    page->madeForNewProject = false;
    page->reopen(file, [this, page = page, name = file.getFileName()](bool ok)
    {
        if (!ok) { failed.push_back(page); skipped.add(name); }
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<ProjectTabs>(this)] { if (safe) safe->reopenNext(); });
    });
}

bool ProjectTabs::holdsRecovery(const juce::File& slot) const
{
    return std::any_of(pages.begin(), pages.end(),
        [&](const auto& page) { return page && page->projectSession().recoverySlotDirectory() == slot; });
}

bool ProjectTabs::showRemainingRecoveries()
{
    const auto entries = recovery::available(front().projectSession().recoveryDirectory());
    if (std::all_of(entries.begin(), entries.end(),
                    [&](const auto& entry) { return holdsRecovery(entry.checkpoint.getParentDirectory()); }))
        return false;
    // Later: the caller is still finishing the copy it opened.
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<ProjectTabs>(this)]
    {
        if (safe && safe->canSwitch()) safe->addTab().showRecoveries();
    });
    return true;
}

void ProjectTabs::requestQuit(std::function<void()> continuation)
{
    front().projectSession().stop();
    if (front().showRecordingStopped())
    {
        if (!front().afterRecordingNotice)
            front().afterRecordingNotice = [this, continuation = std::move(continuation)] { requestQuit(continuation); };
        return;
    }
    std::vector<juce::Component::SafePointer<MainComponent>> unsaved;
    juce::StringArray names;
    for (auto& page : pages)
        if (!page->isLoading() && page->hasUnsavedChanges())
        {
            unsaved.push_back(page.get());
            names.add(page->tabName());
        }
    if (unsaved.size() < 2) { reviewForQuit(std::move(unsaved), false, std::move(continuation)); return; }
    question = style::Dialog::showScopedAsync(style::Dialog::Options()
            .withTitle(juce::String(static_cast<int>(unsaved.size())) + " projects have unsaved changes")
            .withMessage(names.joinIntoString(juce::String::fromUTF8(" \xc2\xb7 "))).withAssociatedComponent(this)
            .withButton("Save all", 1).withButton(juce::String::fromUTF8("Review each\xe2\x80\xa6"), 2).withButton("Cancel", 0),
        [this, unsaved, continuation](int answer)
        {
            if (answer != 0) reviewForQuit(unsaved, answer == 1, continuation);
        });
}

// Tab by tab: a cancelled dialog or save simply never continues, which stops the quit.
void ProjectTabs::reviewForQuit(std::vector<juce::Component::SafePointer<MainComponent>> left, bool saveAll,
                                std::function<void()> continuation)
{
    if (left.empty()) { finishQuit(continuation); return; }
    auto* page = left.front().getComponent();
    left.erase(left.begin());
    if (page == nullptr) { reviewForQuit(std::move(left), saveAll, std::move(continuation)); return; }
    for (int i = 0; i < tabCount(); ++i)
        if (pages[(size_t) i].get() == page) selectTab(i);
    if (page != &front()) return;
    const auto next = [this, left, saveAll, continuation] { reviewForQuit(left, saveAll, continuation); };
    if (saveAll) page->saveForQuit([next](bool saved) { if (saved) next(); });
    else page->askToDiscard(next);
}

void ProjectTabs::finishQuit(const std::function<void()>& continuation)
{
    rememberTabs();
    stopTimer();
    for (auto& page : pages) page->retireRecovery();
    continuation();
}

void ProjectTabs::rememberTabs()
{
    if (reopening) return;
    ProjectSession::OpenTabs open;
    for (int i = 0; i < tabCount(); ++i)
    {
        const auto file = pages[(size_t) i]->documentFile();
        if (file == juce::File()) continue;
        if (i == current) open.front = static_cast<int>(open.files.size());
        open.files.push_back(file);
    }
    // Before the first project opens the list from the last quit is still to be read.
    if (!open.files.empty()) remembered = true;
    if (remembered) front().projectSession().rememberOpenTabs(open);
}

void ProjectTabs::updateRow()
{
    std::vector<style::ProjectTabRow::Tab> shown;
    for (int i = 0; i < tabCount(); ++i)
    {
        auto& page = *pages[(size_t) i];
        shown.push_back({ page.tabName(), i < 9 ? front().shortcutText(command::goToProjectTab1 + i) : juce::String(),
                          page.projectSession().isModified(), page.isRecordingNow(), page.isLoading() });
    }
    const bool joined = frontTabAtLeft();
    row.setTabs(std::move(shown), current, front().isRecordingNow());
    if (joined != frontTabAtLeft()) front().repaint(front().transportBounds);
    row.setNewTooltip("New project " + front().shortcutText(command::newDocument));
}

void ProjectTabs::timerCallback()
{
    updateRow();
    rememberTabs();
}
}
