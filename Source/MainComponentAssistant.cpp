// D89: the AI side of the window: the tool layer's hooks, the Assistant drawer, the MCP server, the
// confirmations, Settings > Assistant and the assistant commands.
#include "MainComponent.h"
#include "CredentialStore.h"
#include "SettingsPanel.h"

namespace composer
{
namespace
{
juce::String utf8(const char* text) { return juce::String::fromUTF8(text); }
const juce::StringArray anthropicModels { "claude-opus-5-5", "claude-sonnet-5-5", "claude-haiku-5-5", "claude-fable-5-2" };
// D132: the reasoning effort, one setting per provider. "default" sends none and leaves it to the provider.
const juce::StringArray effortValues { "default", "low", "medium", "high" };
const juce::StringArray effortLabels { "Provider default", "Low", "Medium", "High" };
const int effortCommands[] { command::assistantEffortDefault, command::assistantEffortLow, command::assistantEffortMedium, command::assistantEffortHigh };
juce::String effortKey(const juce::String& provider) { return "ai.effort." + provider; }
}

bool MainComponent::aiSetting(const char* key) const { return session.applicationSettings().getBoolValue(key, false); }
void MainComponent::storeAiSetting(const char* key, const juce::var& value)
{
    auto& settings = session.applicationSettings();
    settings.setValue(key, value);
    if (!settings.saveIfNeeded()) showStatus("Cannot save the Assistant settings.", true);
}
assistant::ProviderSettings MainComponent::providerSettings() const
{
    auto& stored = session.applicationSettings();
    assistant::ProviderSettings result;
    result.provider = stored.getValue("ai.provider") == "openai" ? "openai" : "anthropic";
    if (result.provider == "openai")
    {
        result.model = stored.getValue("ai.model.openai", "gpt-5");
        result.endpoint = stored.getValue("ai.endpoint.openai", "https://api.openai.com/v1");
    }
    else result.model = stored.getValue("ai.model.anthropic", "claude-opus-5-5");
    result.effort = stored.getValue(effortKey(result.provider), "medium");
    if (result.effort == "default") result.effort = {};
    return result;
}

void MainComponent::initialiseAssistant(const juce::File& settingsDirectory)
{
    mcp = tabs ? tabs->mcpServer() : nullptr;
    const bool shared = mcp != nullptr;
    if (!shared) mcp = std::make_shared<McpServer>(toolLayer, settingsDirectory);
    juce::Component::SafePointer<MainComponent> safe(this);
    toolLayer.onChanged = [safe] { if (safe) safe->refresh(); };
    toolLayer.unavailable = [this]() -> juce::String
    {
        if (chooserView || loadingView) return "Clef has no session open yet.";
        if (!session.isFront()) return "Clef is showing another project.";
        if (rendering || araRendering || glueRendering) return "Clef is rendering.";
        if (settingsWindow) return "The Settings window is open in Clef.";
        if (session.isRecording()) return "Clef is recording.";
        return {};
    };
    toolLayer.inCommandContext = [this](const std::function<void()>& work)
    {
        const juce::ScopedValueSetter<std::optional<CommandContext>> scope(commandContextOverride, CommandContext::parts);
        work();
    };
    toolLayer.confirm = [this](const ToolLayer::Question& question, ToolLayer::Answer answer)
    {
        questions.push_back({ question, std::move(answer) });
        showNextQuestion();
    };
    toolLayer.renderRunner = [this](const renderExport::Settings& settings, const std::vector<ProjectSession::RenderFile>& plan)
    {
        const juce::ScopedValueSetter<bool> busy(rendering, true);
        renderStatus = std::make_unique<RenderStatusView>(plan, settings.realTime);
        addAndMakeVisible(*renderStatus);
        renderStatus->setBounds(getLocalBounds());
        renderStatus->toFront(true);
        ProjectSession::RenderOutcome outcome;
        const auto result = session.render(settings, plan, renderExport::lameExecutable(session.lamePath()),
            [this](const ProjectSession::RenderProgress& p) { renderStatus->setProgress(p); return !renderStatus->cancelled; }, outcome);
        renderStatus.reset();
        return result;
    };
    toolLayer.newDocumentKeepsProject = tabs != nullptr;
    toolLayer.newDocumentRunner = [this](const juce::File& package)
    {
        // The tool asked the composer first, so the discard question is already answered. D111: the new tab
        // takes the front once this call has returned.
        if (tabs == nullptr) createFromTemplate(package);
        else juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(this), package]
        {
            if (safe) safe->inNewTab([package](MainComponent& target) { target.createFromTemplate(package); });
        });
        return juce::Result::ok();
    };
    toolLayer.bounceRunner = [this](const ProjectSession::BounceSettings& settings, const ProjectSession::BounceSource& source)
    {
        const auto plan = session.bouncePlan(settings, source);
        if (plan.targets.empty()) return juce::Result::fail(plan.refusal);
        juce::StringArray names;
        for (const auto& target : plan.targets) names.add(target.trackName + utf8(" \xc2\xb7 ") + target.name);
        const juce::ScopedValueSetter<bool> busy(rendering, true);
        renderStatus = std::make_unique<RenderStatusView>(names, utf8("BOUNCE \xc2\xb7 RENDERING"), "Bouncing",
                                                          "Cancel leaves the project as it was; no file is kept.");
        addAndMakeVisible(*renderStatus);
        renderStatus->setBounds(getLocalBounds());
        renderStatus->toFront(true);
        int parts = 0, tracks = 0;
        const auto result = session.bounceInPlace(settings, source, [this](const ProjectSession::BounceProgress& p)
        {
            ProjectSession::RenderProgress shown;
            shown.file = p.part; shown.files = p.parts; shown.fileProgress = p.partProgress; shown.total = p.total; shown.name = p.name; shown.preparing = p.preparing;
            renderStatus->setProgress(shown);
            return !renderStatus->cancelled;
        }, &parts, &tracks);
        renderStatus.reset();
        return result;
    };
    // A question on screen owns the keyboard: no command runs under it.
    commands.suspended = [this, before = commands.suspended] { return assistantQuestion != nullptr || (before && before()); };

    chat.onChanged = [this] { refreshAssistant(); };
    chat.onStop = [this] { withdrawQuestions("ASSISTANT"); }; // so the turn can end
    bindMcp();

    addChildComponent(assistantPanel);
    assistantPanel.onClose = [this] { commands.invoke(command::toggleAssistant); };
    assistantPanel.onTurnOn = [this] { commands.invoke(command::toggleAiChat); };
    assistantPanel.onAddKey = [this] { commands.invoke(command::setApiKey); };
    assistantPanel.onStop = [this] { commands.invoke(command::stopAiTurn); };
    assistantPanel.onNewConversation = [this] { chat.newConversation(); };
    assistantPanel.onModelMenu = [this](juce::Component& anchor) { showModelMenu(anchor); };
    addAndMakeVisible(assistantButton);
    assistantButton.setTitle("Show Assistant");
    assistantButton.setClickingTogglesState(false);
    assistantButton.setMouseClickGrabsKeyboardFocus(false);
    assistantButton.onClick = [this] { commands.invoke(command::toggleAssistant); };
    addChildComponent(mcpIndicator);
    mcpIndicator.setText(utf8("\xe2\x97\x8f MCP"), juce::dontSendNotification);
    mcpIndicator.setColour(juce::Label::textColourId, palette::accent);
    mcpIndicator.setFont(style::font(11.0f));
    mcpIndicator.setTooltip("An MCP client is connected");

    conversationDocument = session.documentNumber();
    hasApiKey = false;
    if (aiSetting("ai.chat")) readKeyState();
    configureAssistant();
    if (aiSetting("ai.mcp") && !mcp->running())
        if (const auto result = mcp->start(); result.failed()) showStatus(result.getErrorMessage(), true);
}
void MainComponent::bindMcp()
{
    mcp->use(toolLayer);
    mcp->onClientsChanged = [this] { refreshAssistant(); };
    mcp->onCall = [this](const juce::String& client, const juce::String& tool, const ToolLayer::Outcome& outcome)
    { chat.addExternalCall(client, tool, outcome.data, outcome.ok, outcome.summary, outcome.undoName); };
}
void MainComponent::shutdownAssistant()
{
    chat.onChanged = nullptr;
    chat.onStop = nullptr;
    if (mcp && mcp->serves(toolLayer)) { mcp->onClientsChanged = nullptr; mcp->onCall = nullptr; }
    mcp.reset();
    questions.clear();
    assistantQuestion.reset();
}
void MainComponent::readKeyState() { hasApiKey = credentials::load(providerSettings().provider).isNotEmpty(); }
void MainComponent::configureAssistant()
{
    const auto settings = providerSettings();
    chat.configure(settings, [provider = settings.provider] { return credentials::load(provider); });
    refreshAssistant();
}
void MainComponent::refreshAssistant()
{
    const auto settings = providerSettings();
    // A local OpenAI-compatible server needs no key.
    const bool needsKey = settings.provider != "openai" || settings.endpoint.contains("api.openai.com");
    const auto state = !aiSetting("ai.chat") ? AssistantPanel::State::off
        : needsKey && !hasApiKey ? AssistantPanel::State::noKey : AssistantPanel::State::ready;
    const auto effortLabel = settings.effort.isEmpty() ? juce::String("Default")
        : effortLabels[juce::jmax(0, effortValues.indexOf(settings.effort))];
    assistantPanel.setState(state, settings.model, assistant::providerName(settings.provider), effortLabel);
    const bool connected = mcp && !mcp->clients().isEmpty();
    if (mcpIndicator.isVisible() != connected) { mcpIndicator.setVisible(connected); resized(); }
    assistantButton.setToggleState(assistantVisible, juce::dontSendNotification);
    if (const auto line = chat.statusLine(); line.isNotEmpty()) showStatus(line);
}
// The conversation lives with the open document.
void MainComponent::pollAssistant()
{
    if (conversationDocument == session.documentNumber()) return;
    if (chat.busy()) { chat.stop(); return; }
    conversationDocument = session.documentNumber();
    chat.newConversation();
}
void MainComponent::withdrawQuestions(const juce::String& sourcePrefix)
{
    std::vector<ToolLayer::Answer> withdrawn;
    for (auto question = questions.begin(); question != questions.end();)
        if (question->first.source.startsWith(sourcePrefix))
        {
            withdrawn.push_back(std::move(question->second));
            question = questions.erase(question);
        }
        else ++question;
    for (auto& answer : withdrawn) answer(false, {});
    if (assistantQuestion && assistantQuestionSource.startsWith(sourcePrefix)) assistantQuestion->answer(false);
}
void MainComponent::showNextQuestion()
{
    if (assistantQuestion || questions.empty()) return;
    auto [question, answer] = std::move(questions.front());
    questions.pop_front();
    assistantQuestionSource = question.source;
    juce::Component::SafePointer<MainComponent> safe(this);
    assistantQuestion = std::make_unique<AssistantQuestion>(question, [safe, answer = std::move(answer)](bool allowed, juce::File folder)
    {
        // The box goes before the call runs, so a render card never sits under it.
        juce::MessageManager::callAsync([safe, answer, allowed, folder]
        {
            if (!safe) return;
            safe->assistantQuestion.reset();
            answer(allowed, folder);
            safe->showNextQuestion();
            if (!safe->assistantQuestion) safe->focusEditor();
        });
    });
    addAndMakeVisible(*assistantQuestion);
    assistantQuestion->setBounds(getLocalBounds());
    assistantQuestion->toFront(true);
    if (auto* window = getTopLevelComponent()) window->toFront(true);
    if (assistantQuestion->isShowing()) assistantQuestion->grabKeyboardFocus();
}
void MainComponent::showModelMenu(juce::Component& anchor)
{
    const auto settings = providerSettings();
    juce::PopupMenu menu;
    if (settings.provider == "anthropic")
        for (int i = 0; i < anthropicModels.size(); ++i) menu.addItem(i + 1, anthropicModels[i], true, anthropicModels[i] == settings.model);
    menu.addSeparator();
    juce::PopupMenu effort;
    const auto current = settings.effort.isEmpty() ? juce::String("default") : settings.effort;
    for (int i = 0; i < effortValues.size(); ++i)
        effort.addItem(200 + i, withShortcut(effortLabels[i], commands.shortcut(effortCommands[i]), "  ", ""), !chat.busy(), effortValues[i] == current);
    menu.addSubMenu("Effort", effort);
    menu.addSeparator();
    menu.addItem(100, utf8("Assistant settings\xe2\x80\xa6"));
    juce::Component::SafePointer<MainComponent> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(anchor), [safe](int chosen)
    {
        if (!safe || chosen <= 0) return;
        if (chosen == 100) { safe->showSettings(settingsAssistant); return; }
        if (chosen >= 200) { safe->commands.invoke(effortCommands[chosen - 200]); return; }
        safe->storeAiSetting("ai.model.anthropic", anthropicModels[chosen - 1]);
        safe->configureAssistant();
    });
}
void MainComponent::askApiKey()
{
    const auto provider = providerSettings().provider;
    juce::Component::SafePointer<MainComponent> safe(this);
    messageBox = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle(assistant::providerName(provider) + " API key")
        .withMessage("Kept in the system credential store, never in the project or in settings files.").withAssociatedComponent(this)
        .withTextField("key", "API key", {}, true).withButton("Save", 1).withButton("Cancel", 0),
        [safe, provider](const style::Dialog::Answer& answer)
        {
            const auto key = answer.text("key").trim();
            if (!safe || answer.result != 1 || key.isEmpty()) return;
            if (safe->showResult(credentials::store(provider, key))) safe->showStatus("API key saved.");
            safe->apiKeyChanged();
        });
}
void MainComponent::apiKeyChanged()
{
    readKeyState();
    refreshAssistant();
    reloadAssistantSettings();
}
void MainComponent::reloadAssistantSettings()
{
    if (!settingsWindow) return;
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(this)]
    {
        if (!safe || !safe->settingsWindow) return;
        if (auto* settings = dynamic_cast<SettingsPanel*>(safe->settingsWindow->getContentComponent()))
            if (settings->category() == settingsAssistant) settings->showCategory(settingsAssistant);
    });
}
juce::String MainComponent::mcpClientConfiguration()
{
    const auto bridge = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getSiblingFile("clef-mcp").getFullPathName();
    return "{ \"mcpServers\": { \"clef\": { \"command\": " + juce::JSON::toString(juce::var(bridge)) + " } } }";
}
std::unique_ptr<juce::Component> MainComponent::makeAssistantSettings()
{
    juce::Component::SafePointer<MainComponent> safe(this);
    auto rows = std::make_unique<SettingsRows>();
    const auto settings = providerSettings();
    const auto toggle = [&](const juce::String& label, const char* key, int id, const juce::String& caption)
    {
        auto button = std::make_unique<juce::ToggleButton>("On");
        button->setTitle(label);
        button->setToggleState(aiSetting(key), juce::dontSendNotification);
        button->onClick = [safe, id] { if (safe) { safe->commands.invoke(id); safe->reloadAssistantSettings(); } };
        rows->add(label, std::move(button), caption);
    };
    toggle("Chat", "ai.chat", command::toggleAiChat, "The Assistant drawer calls the model and acts on the open project. Off by default.");

    auto provider = std::make_unique<style::SegmentedControl>(juce::StringArray { "Anthropic", "OpenAI-compatible" });
    provider->setTitle("Assistant provider");
    provider->setSelected(settings.provider == "openai" ? 1 : 0);
    provider->onSelect = [safe](int i)
    {
        if (!safe || safe->chat.busy()) return;
        safe->storeAiSetting("ai.provider", i == 1 ? "openai" : "anthropic");
        if (safe->aiSetting("ai.chat")) safe->readKeyState();
        safe->configureAssistant();
        safe->reloadAssistantSettings();
    };
    rows->add("Provider", std::move(provider));

    struct KeyRow final : juce::Component
    {
        juce::Label value;
        juce::TextButton replace, remove { "Remove" };
        void resized() override
        {
            auto area = getLocalBounds();
            remove.setBounds(area.removeFromRight(80));
            area.removeFromRight(8);
            replace.setBounds(area.removeFromRight(90));
            value.setBounds(area);
        }
    };
    auto key = std::make_unique<KeyRow>();
    const auto stored = credentials::load(settings.provider);
    // Only the ends are ever shown.
    key->value.setText(stored.isEmpty() ? juce::String("None") : stored.substring(0, 7) + utf8("\xe2\x80\xa6\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2") + stored.getLastCharacters(3),
                       juce::dontSendNotification);
    key->replace.setButtonText(stored.isEmpty() ? utf8("Add\xe2\x80\xa6") : utf8("Replace\xe2\x80\xa6"));
    key->replace.setTitle("Set API key");
    key->remove.setTitle("Remove API key");
    key->remove.setEnabled(stored.isNotEmpty());
    key->remove.setColour(juce::TextButton::textColourOffId, palette::danger);
    key->replace.onClick = [safe] { if (safe) safe->commands.invoke(command::setApiKey); };
    key->remove.onClick = [safe] { if (safe) safe->commands.invoke(command::removeApiKey); };
    for (auto* child : std::initializer_list<juce::Component*> { &key->value, &key->replace, &key->remove }) key->addAndMakeVisible(child);
    rows->add("API key", std::move(key), "Kept in the macOS Keychain, one key per provider. Never in the project or in settings files.");

    const auto textSetting = [&](const juce::String& label, const juce::String& value, const char* settingKey, bool editable, const juce::String& caption)
    {
        auto field = std::make_unique<juce::TextEditor>();
        field->setTitle(label);
        field->setText(value, juce::dontSendNotification);
        field->setEnabled(editable);
        auto* raw = field.get();
        const auto commit = [safe, raw, settingKey]
        {
            if (!safe || safe->chat.busy() || raw->getText().trim().isEmpty()) return;
            safe->storeAiSetting(settingKey, raw->getText().trim());
            safe->configureAssistant();
        };
        field->onReturnKey = commit;
        field->onFocusLost = commit;
        rows->add(label, std::move(field), caption);
    };
    const bool openai = settings.provider == "openai";
    textSetting("Endpoint", settings.endpoint, "ai.endpoint.openai", openai, "Editable for OpenAI-compatible servers, e.g. http://localhost:11434/v1 for Ollama.");
    if (openai) textSetting("Model", settings.model, "ai.model.openai", true, "The model's name as the server knows it.");
    else
    {
        auto models = std::make_unique<juce::ComboBox>();
        models->setTitle("Assistant model");
        models->addItemList(anthropicModels, 1);
        models->setText(settings.model, juce::dontSendNotification);
        auto* box = models.get();
        models->onChange = [safe, box] { if (safe && !safe->chat.busy()) { safe->storeAiSetting("ai.model.anthropic", box->getText()); safe->configureAssistant(); } };
        rows->add("Model", std::move(models));
    }
    {
        auto effort = std::make_unique<juce::ComboBox>();
        effort->setTitle("Assistant effort");
        effort->addItemList(effortLabels, 1);
        const auto current = settings.effort.isEmpty() ? juce::String("default") : settings.effort;
        effort->setSelectedItemIndex(juce::jmax(0, effortValues.indexOf(current)), juce::dontSendNotification);
        auto* box = effort.get();
        effort->onChange = [safe, box] { if (safe) safe->commands.invoke(effortCommands[juce::jlimit(0, 3, box->getSelectedItemIndex())]); };
        rows->add("Effort", std::move(effort), "How hard the model reasons before it answers. Higher is slower and costs more. "
                  "Provider default sends no setting, for servers that do not accept one.");
    }

    const auto clients = mcp->clients();
    toggle("MCP server", "ai.mcp", command::toggleMcpServer,
           "MCP clients drive Clef while it runs. This computer only. " + (!mcp->running() ? juce::String("Off by default.")
           : clients.isEmpty() ? juce::String("Listening.") : "Connected: " + clients.joinIntoString(", ") + "."));

    struct CopyRow final : juce::Component
    {
        juce::TextEditor value;
        juce::TextButton copy { "Copy" };
        void resized() override
        {
            auto area = getLocalBounds();
            copy.setBounds(area.removeFromRight(70));
            area.removeFromRight(8);
            value.setBounds(area);
        }
    };
    auto config = std::make_unique<CopyRow>();
    const auto text = mcpClientConfiguration();
    config->value.setTitle("MCP client configuration");
    config->value.setReadOnly(true);
    config->value.setText(text, juce::dontSendNotification);
    config->copy.setTitle("Copy MCP client configuration");
    config->copy.onClick = [text] { juce::SystemClipboard::copyTextToClipboard(text); };
    config->addAndMakeVisible(config->value);
    config->addAndMakeVisible(config->copy);
    rows->add("Client configuration", std::move(config), "Paste it into the client's MCP settings.");
    auto token = std::make_unique<juce::TextButton>("New token");
    token->setEnabled(mcp->running());
    token->onClick = [safe] { if (safe) { safe->commands.invoke(command::newMcpToken); safe->reloadAssistantSettings(); } };
    rows->add("Access token", std::move(token), "Disconnects every client; they reconnect through clef-mcp.");
    return rows;
}
void MainComponent::addAssistantCommands(std::vector<Commands::Entry>& entries)
{
    const auto always = [] { return true; };
    const auto add = [&](int id, juce::String name, juce::String description, juce::Array<juce::KeyPress> keys,
                         std::function<void()> run, std::function<bool()> enabled)
    { entries.push_back({ id, std::move(name), "Assistant", std::move(description), std::move(keys), std::move(run), std::move(enabled) }); };
    const auto restartServer = [this](bool wanted)
    {
        withdrawQuestions("MCP");
        if (!wanted) { mcp->stop(); showStatus("MCP server off."); }
        else if (showResult(mcp->start())) showStatus("MCP server listening on this computer.");
        storeAiSetting("ai.mcp", mcp->running());
        refreshAssistant();
    };
    add(command::toggleAssistant, "Show Assistant", "Show or hide the Assistant drawer docked right", {},
        [this]
        {
            assistantVisible = !assistantVisible;
            if (assistantVisible) playlistVisible = monitorFxVisible = browserVisible = visibilityVisible = false;
            refresh();
            refreshAssistant();
            if (assistantVisible && assistantPanel.message().isShowing() && assistantPanel.message().isEnabled()) assistantPanel.message().grabKeyboardFocus();
        }, always);
    add(command::toggleAiChat, "AI chat on or off", "Let the Assistant drawer call the model and act on the open project", {},
        [this]
        {
            const bool wanted = !aiSetting("ai.chat");
            if (!wanted) chat.stop();
            storeAiSetting("ai.chat", wanted);
            if (wanted) readKeyState();
            refreshAssistant();
        }, always);
    add(command::toggleMcpServer, "MCP server on or off", "Let MCP clients on this computer drive Clef while it runs", {},
        [this, restartServer] { restartServer(!mcp->running()); }, always);
    add(command::newMcpToken, "New MCP access token", "Disconnect every MCP client and change the token", {},
        [this, restartServer] { restartServer(true); }, [this] { return mcp && mcp->running(); });
    add(command::stopAiTurn, "Stop AI turn", "Cancel the running Assistant turn between tool calls",
        { juce::KeyPress('.', juce::ModifierKeys::commandModifier, 0) }, [this] { chat.stop(); }, [this] { return chat.busy(); });
    for (int i = 0; i < effortValues.size(); ++i)
        add(effortCommands[i], "Assistant effort: " + effortLabels[i],
            i == 0 ? juce::String("Send no reasoning effort and let the provider choose") : "The Assistant model reasons with " + effortLabels[i].toLowerCase() + " effort", {},
            [this, i]
            {
                storeAiSetting(effortKey(providerSettings().provider).toRawUTF8(), effortValues[i]);
                configureAssistant();
                showStatus("Assistant effort: " + effortLabels[i] + ".");
            }, [this] { return !chat.busy(); });
    add(command::setApiKey, "Set API key", "Add or replace the Assistant's API key for the chosen provider", {}, [this] { askApiKey(); }, always);
    add(command::removeApiKey, "Remove API key", "Delete the chosen provider's API key from the system credential store", {},
        [this]
        {
            if (showResult(credentials::remove(providerSettings().provider))) showStatus("API key removed.");
            apiKeyChanged();
        }, always);
}
}
