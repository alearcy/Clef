#pragma once
#include "MainComponent.h"
#include <ComposerStyleTabs.h>

namespace composer
{
// D111: the window's content: the tab row and one MainComponent per open project, only the front one visible.
// All projects share one engine host and one MCP server.
class ProjectTabs final : public juce::Component, public ProjectTabHost, private juce::Timer
{
public:
    explicit ProjectTabs(const juce::File& settingsDirectory);
    ~ProjectTabs() override;
    void startup() { front().startup(); }
    void startStartupUpdateCheck() { if (updates) updates->checkAsync(false); } // D138
    void openFromFinder(const juce::File& file) { front().openFromFinder(file); }
    void requestQuit(std::function<void()>);
    std::function<void(juce::String)> onTitleChanged;
    MainComponent& front() const { return *pages[(size_t) current]; }
    void paint(juce::Graphics& g) override { g.fillAll(palette::background); }
    void resized() override;
    bool frontTabAtLeft() const override
    {
        const auto* active = row.tabButton(current);
        return active && active->getX() == style::metrics::workspacePadding;
    }

    bool canSwitch() const override { return !pages.empty() && front().canLeave(); } // empty while the first is built
    int tabCount() const override { return static_cast<int>(pages.size()); }
    void selectTab(int) override;
    void stepTab(int delta) override;
    MainComponent& tabForNewProject() override;
    bool bringForward(const juce::File&) override;
    void closeTab(MainComponent&, const juce::String& status = {}) override;
    bool reopenTabs() override;
    bool showRemainingRecoveries() override;
    bool holdsRecovery(const juce::File& slot) const override;
    std::shared_ptr<McpServer> mcpServer() override { return mcp; }
    std::shared_ptr<releaseUpdate::ReleaseUpdateService> releaseUpdates() override { return updates; }

private:
    friend struct ProjectTabChecks;
    MainComponent& addTab() override;
    void showTab(int);
    void removeTab(MainComponent&, const juce::String& status);
    void reopenNext();
    void finishQuit(const std::function<void()>&);
    void reviewForQuit(std::vector<juce::Component::SafePointer<MainComponent>>, bool saveAll, std::function<void()>);
    void rememberTabs();
    void updateRow();
    void timerCallback() override;

    juce::File settings;
    std::shared_ptr<EngineHost> engine;
    std::shared_ptr<McpServer> mcp;
    std::shared_ptr<releaseUpdate::ReleaseUpdateService> updates = std::make_shared<releaseUpdate::ReleaseUpdateService>();
    style::ProjectTabRow row;
    std::vector<std::unique_ptr<MainComponent>> pages;
    int current = 0;
    // The remembered tabs still to open, and what could not be.
    std::vector<std::pair<juce::Component::SafePointer<MainComponent>, juce::File>> pending;
    std::vector<juce::Component::SafePointer<MainComponent>> failed;
    juce::StringArray skipped;
    bool reopening = false;
    style::ScopedDialog question;
    bool remembered = false;
};
}
