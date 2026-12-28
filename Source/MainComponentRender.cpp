#include "MainComponent.h"
#include "TrackDisable.h"
#include "ProjectPackage.h"
#include "AudioImportViews.h"
#include "GridControls.h"
#include "AudioInputPermission.h"
#include "TrackCreationMenu.h"
#include "AudioSettingsPanel.h"
#include "SettingsPanel.h"
#include "MarkerList.h"
#include "MenuAnchor.h"
#include "InstrumentOutputsView.h"
#include "LinkedTrackViews.h"
#include "PluginPicker.h"
#include "SidechainHeader.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <iterator>
#include <optional>
#include "MainComponentHelpers.h"

namespace composer
{
// D87: Edit with ARA plugin. With one plugin able to take the selection it is used; with several, the caller
// names one or a menu asks. Parts already in another ARA plugin are switched only after a confirmation.
void MainComponent::editWithAra(juce::String plugin)
{
    const auto parts = session.selectedArrangementParts();
    std::vector<ProjectSession::AraPlugin> usable;
    for (const auto& candidate : session.araPlugins())
        if (session.canEditWithAra(parts, candidate.id) && (plugin.isEmpty() || candidate.id == plugin)) usable.push_back(candidate);
    if (usable.empty()) { showStatus("Select an audio part to edit with an ARA plugin.", true); return; }
    juce::Component::SafePointer<MainComponent> safe(this);
    if (usable.size() > 1)
    {
        juce::PopupMenu menu;
        for (size_t i = 0; i < usable.size(); ++i) menu.addItem(static_cast<int>(i) + 1, usable[i].name);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(arrangement), [safe, usable](int chosen)
        { if (safe && chosen > 0) safe->editWithAra(usable[static_cast<size_t>(chosen) - 1].id); });
        return;
    }
    const auto chosen = usable.front();
    const auto enter = [safe, parts, chosen]
    {
        if (!safe) return;
        safe->araPanel.release(); // a part that changes plugin closes the first one's editor
        if (safe->showResult(safe->session.editWithAra(parts, chosen.id))) safe->openAraEditor();
        else safe->refresh();
    };
    if (!session.araEditSwitchesPlugin(parts, chosen.id)) { enter(); return; }
    style::NoticeContent content;
    content.question = true;
    content.heading = "Edit with " + chosen.name + "?";
    content.body = "Some selected parts are edited in another ARA plugin. Their edits there are discarded; Undo brings them back.";
    content.secondary = "Cancel";
    content.primary = "Edit with " + chosen.name + juce::String::fromUTF8(" \xe2\x86\xa9");
    const auto close = [safe] { juce::MessageManager::callAsync([safe] { if (safe) { safe->araQuestion.reset(); safe->araPanel.setCovered(false); safe->focusEditor(); } }); };
    araPanel.setCovered(true); // the plugin's native view would sit above the question
    araQuestion = std::make_unique<style::NoticeBox>(content, nullptr, [close, enter] { close(); juce::MessageManager::callAsync(enter); }, close);
    addAndMakeVisible(*araQuestion);
    araQuestion->setBounds(getLocalBounds());
    araQuestion->toFront(true);
    // After the command's own focus move: Return and Escape belong to the question while it shows.
    juce::MessageManager::callAsync([safe] { if (safe && safe->araQuestion && safe->araQuestion->isShowing()) safe->araQuestion->grabKeyboardFocus(); });
}
// D123: a question over the window while the ARA editor hides (the plugin's native view would sit above it).
void MainComponent::askAra(style::NoticeContent content, std::function<void()> primary, std::function<void()> secondary)
{
    juce::Component::SafePointer<MainComponent> safe(this);
    content.question = true;
    const auto close = [safe] { juce::MessageManager::callAsync([safe] { if (safe) { safe->araQuestion.reset(); safe->araPanel.setCovered(false); safe->focusEditor(); } }); };
    araPanel.setCovered(true);
    araQuestion = std::make_unique<style::NoticeBox>(content,
        secondary ? std::function<void()>([close, secondary] { close(); juce::MessageManager::callAsync(secondary); }) : std::function<void()>(close),
        [close, primary] { close(); juce::MessageManager::callAsync(primary); }, close);
    addAndMakeVisible(*araQuestion);
    araQuestion->setBounds(getLocalBounds());
    araQuestion->toFront(true);
    juce::MessageManager::callAsync([safe] { if (safe && safe->araQuestion && safe->araQuestion->isShowing()) safe->araQuestion->grabKeyboardFocus(); });
}
void MainComponent::showTrackAraPicker(juce::Component* clicked)
{
    const auto track = session.selectedTrackIdentity();
    if (!trackKind::isAudio(track)) return;
    juce::PopupMenu menu;
    menu.setLookAndFeel(&look);
    menu.addSectionHeader("ARA PLUGINS");
    const auto plugins = session.araPlugins();
    const auto current = session.trackAra(track).id;
    if (plugins.empty()) menu.addSectionHeader("No ARA plugin scanned");
    for (size_t i = 0; i < plugins.size(); ++i)
    {
        juce::PopupMenu::Item item(plugins[i].name);
        item.itemID = 10 + static_cast<int>(i);
        item.isTicked = plugins[i].id == current;
        item.isEnabled = session.canSetTrackAra(track, plugins[i].id);
        menu.addItem(std::move(item));
    }
    menu.addSeparator();
    {
        juce::PopupMenu::Item item(juce::String::fromUTF8("Discover plugins…"));
        item.itemID = 1;
        item.shortcutKeyDescription = commands.shortcut(command::discoverPlugins);
        menu.addItem(std::move(item));
    }
    juce::Component::SafePointer<MainComponent> safe(this);
    menu.showMenuAsync(menuOptions(clicked, { "ara" }), [safe, plugins](int id)
    {
        if (!safe || id == 0) return;
        if (id == 1) { safe->showPluginSettings(); return; }
        if (const auto index = static_cast<size_t>(id - 10); id >= 10 && index < plugins.size()) safe->setTrackAraPlugin(plugins[index].id);
    });
}
void MainComponent::showTrackAraMenu(juce::Component* clicked)
{
    const auto track = session.selectedTrackIdentity();
    const auto slot = session.trackAra(track);
    if (slot.id.isEmpty()) { showTrackAraPicker(clicked); return; }
    juce::PopupMenu menu, change;
    menu.setLookAndFeel(&look);
    const auto plugins = session.araPlugins();
    for (size_t i = 0; i < plugins.size(); ++i)
    {
        juce::PopupMenu::Item item(plugins[i].name);
        item.itemID = 10 + static_cast<int>(i);
        item.isTicked = plugins[i].id == slot.id;
        item.isEnabled = session.canSetTrackAra(track, plugins[i].id);
        change.addItem(std::move(item));
    }
    const auto add = [&](int itemID, int commandID, const juce::String& text, bool enabled)
    {
        juce::PopupMenu::Item item(text);
        item.itemID = itemID;
        item.isEnabled = enabled;
        if (commandID != 0) item.shortcutKeyDescription = commands.shortcut(commandID);
        menu.addItem(std::move(item));
    };
    // D88 for the slot's plugin: the quarantine entries lead while it is held.
    focusPlugin(slot.id);
    if (session.quarantineReason(slot.id).isNotEmpty()) addQuarantineItems(menu, slot.id, 40);
    menu.addSubMenu("Change ARA plugin", change, commands.enabled(command::araTrackSet));
    add(2, 0, "Open ARA editor", slot.problem.isEmpty() && slot.followers > 0);
    menu.addSeparator();
    add(3, command::araTrackRender, "Render track ARA to audio", commands.enabled(command::araTrackRender));
    add(4, command::araTrackRemove, juce::String::fromUTF8("Remove track ARA…"), commands.enabled(command::araTrackRemove));
    if (session.quarantineReason(slot.id).isEmpty() && slot.problem.isEmpty())
    {
        menu.addSeparator();
        addQuarantineItems(menu, slot.id, 40);
    }
    juce::Component::SafePointer<MainComponent> safe(this);
    menu.showMenuAsync(menuOptions(clicked, { "ara" }), [safe, plugins](int id)
    {
        if (!safe || id == 0) return;
        if (id == 2) safe->openTrackAraEditor();
        else if (id == 3) safe->commands.invoke(command::araTrackRender);
        else if (id == 4) safe->commands.invoke(command::araTrackRemove);
        else if (id >= 40 && id <= 43)
            safe->commands.invoke(id == 40 ? command::pluginRetryQuarantined : id == 41 ? command::pluginReleaseQuarantined
                                  : id == 42 ? command::showQuarantinedPlugins : command::pluginQuarantine);
        else if (const auto index = static_cast<size_t>(id - 10); id >= 10 && index < plugins.size()) safe->setTrackAraPlugin(plugins[index].id);
    });
}
void MainComponent::setTrackAraPlugin(juce::String plugin)
{
    const auto track = session.selectedTrackIdentity();
    if (plugin.isEmpty()) { showTrackAraPicker(); return; }
    if (!session.canSetTrackAra(track, plugin)) { showStatus("Select an audio track and an available ARA plugin.", true); return; }
    juce::String name;
    for (const auto& candidate : session.araPlugins()) if (candidate.id == plugin) name = candidate.name;
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto apply = [safe, track, plugin]
    {
        if (!safe) return;
        safe->araPanel.release(); // followers switching plugin close the first one's editor
        if (safe->showResult(safe->session.setTrackAra(track, plugin))) { safe->refresh(); safe->openTrackAraEditor(); }
        else safe->refresh();
    };
    if (!session.trackAraSwitchesPlugin(track, plugin)) { apply(); return; }
    const auto slot = session.trackAra(track);
    style::NoticeContent content;
    content.heading = juce::String::fromUTF8("Switch \u201c") + session.trackName(track) + juce::String::fromUTF8("\u201d from ") + slot.name + " to " + name + "?";
    content.body = "The " + slot.name + " edits of " + juce::String(slot.followers) + (slot.followers == 1 ? " part are" : " parts are")
                 + " discarded. You can undo this.";
    content.secondary = "Cancel";
    content.primary = juce::String::fromUTF8("Switch \xe2\x86\xa9");
    askAra(content, apply);
}
void MainComponent::renderTrackAra()
{
    const auto track = session.selectedTrackIdentity();
    if (!session.canRenderTrackAra(track)) return;
    // The parts that follow the slot render through the D87 overlay; the slot stays.
    araPanel.release();
    juce::Result result = juce::Result::ok();
    {
        const juce::ScopedValueSetter<bool> busy(araRendering, true);
        araRenderView = std::make_unique<AraRenderOverlay>(juce::StringArray { session.trackName(track) });
        addAndMakeVisible(*araRenderView);
        araRenderView->setBounds(getLocalBounds());
        araRenderView->toFront(false);
        setEnabled(false);
        juce::MouseCursor::showWaitCursor();
        showStatus(juce::String::fromUTF8("Rendering ARA to audio\xe2\x80\xa6"));
        result = session.renderTrackAra(track);
        juce::MouseCursor::hideWaitCursor();
        setEnabled(true);
        araRenderView.reset();
    }
    if (showResult(result)) showStatus("The track's ARA parts are rendered to audio.");
    refresh();
}
void MainComponent::removeTrackAra()
{
    const auto track = session.selectedTrackIdentity();
    if (!session.canRemoveTrackAra(track)) return;
    const auto slot = session.trackAra(track);
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto run = [safe, track](bool render)
    {
        if (!safe) return;
        safe->araPanel.release();
        juce::Result result = juce::Result::ok();
        if (render)
        {
            const juce::ScopedValueSetter<bool> busy(safe->araRendering, true);
            safe->araRenderView = std::make_unique<AraRenderOverlay>(juce::StringArray { safe->session.trackName(track) });
            safe->addAndMakeVisible(*safe->araRenderView);
            safe->araRenderView->setBounds(safe->getLocalBounds());
            safe->araRenderView->toFront(false);
            safe->setEnabled(false);
            juce::MouseCursor::showWaitCursor();
            result = safe->session.removeTrackAra(track, true);
            juce::MouseCursor::hideWaitCursor();
            safe->setEnabled(true);
            safe->araRenderView.reset();
        }
        else result = safe->session.removeTrackAra(track, false);
        safe->showResult(result);
        safe->refresh();
    };
    if (slot.followers == 0) { run(false); return; }
    style::NoticeContent content;
    content.heading = "Remove " + slot.name + juce::String::fromUTF8(" from \u201c") + session.trackName(track) + juce::String::fromUTF8("\u201d?");
    content.body = juce::String(slot.followers) + (slot.followers == 1 ? " part follows" : " parts follow")
                 + " the track. Render keeps their edits in new files; Remove returns them to their original audio."
                 + (slot.own > 0 ? " " + juce::String(slot.own) + (slot.own == 1 ? " part with its own plugin is" : " parts with their own plugin are") + " not affected." : juce::String());
    content.cancel = "Cancel";
    content.secondary = "Remove all";
    content.primary = juce::String::fromUTF8("Render all \xe2\x86\xa9");
    if (!session.canRenderTrackAra(track)) content.primary = {}; // a missing plugin cannot render: Remove only
    askAra(content, [run] { run(true); }, [run] { run(false); });
}
void MainComponent::openTrackAraEditor()
{
    const int track = session.selectedTrackIndex();
    std::vector<juce::ValueTree> parts;
    for (const auto& part : session.parts())
        if (part.track == track && session.isAraPart(part.identity)) parts.push_back(part.identity);
    if (parts.empty()) return;
    session.selectParts(parts, parts.front());
    openAraEditor();
    refresh();
}
void MainComponent::followTrackAra()
{
    const auto parts = session.selectedArrangementParts();
    if (!session.canFollowTrackAra(parts)) return;
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto apply = [safe, parts]
    {
        if (!safe) return;
        safe->araPanel.release();
        safe->showResult(safe->session.followTrackAra(parts));
        safe->refresh();
    };
    if (!session.followTrackAraDiscards(parts)) { apply(); return; }
    style::NoticeContent content;
    content.heading = "Follow the track's ARA plugin?";
    content.body = "Parts with their own ARA plugin lose its edits and take the track's. You can undo this.";
    content.secondary = "Cancel";
    content.primary = juce::String::fromUTF8("Follow track \xe2\x86\xa9");
    askAra(content, apply);
}
// Render ARA to audio blocks while the plugin renders and runs the message loop for it: the window takes no
// input and every command is suspended until it returns.
bool MainComponent::renderAraParts(const std::vector<juce::ValueTree>& parts)
{
    if (araRendering) return false;
    araPanel.release(); // the editor of a part that leaves ARA closes first
    juce::Result result = juce::Result::ok();
    {
        const juce::ScopedValueSetter<bool> busy(araRendering, true);
        juce::StringArray names;
        for (const auto& part : parts) if (session.canRenderAra({ part })) names.add(session.partName(part));
        araRenderView = std::make_unique<AraRenderOverlay>(names);
        addAndMakeVisible(*araRenderView);
        araRenderView->setBounds(getLocalBounds());
        araRenderView->toFront(false);
        setEnabled(false);
        juce::MouseCursor::showWaitCursor();
        showStatus(juce::String::fromUTF8("Rendering ARA to audio\xe2\x80\xa6"));
        result = session.renderAra(parts);
        juce::MouseCursor::hideWaitCursor();
        setEnabled(true);
        araRenderView.reset();
    }
    const bool ok = showResult(result);
    if (ok) showStatus(parts.size() > 1 ? "The ARA parts are rendered to audio." : "The ARA part is rendered to audio.");
    refresh();
    return ok;
}
// D79: glue. MIDI parts alone join at once; audio is rendered; MIDI with audio asks first (board 2).
void MainComponent::glueParts(const std::vector<juce::ValueTree>& parts)
{
    if (glueRendering || glueQuestion) return;
    const auto groups = session.glueGroups(parts);
    if (groups.empty()) { showStatus("Glue: choose two or more parts on a track.", true); return; }
    if (const auto refusal = session.glueRefusal(groups); refusal.isNotEmpty()) { showStatus(refusal, true); return; }
    std::vector<const ProjectSession::GlueGroup*> hybrid, audio;
    for (const auto& group : groups)
    {
        if (group.kind == ProjectSession::GlueKind::hybrid) hybrid.push_back(&group);
        if (group.kind == ProjectSession::GlueKind::audio) audio.push_back(&group);
    }
    if (hybrid.empty()) { runGlue(parts); return; }
    style::NoticeContent content;
    content.question = true;
    if (hybrid.size() == 1 && audio.empty())
    {
        const auto& group = *hybrid.front();
        juce::StringArray midi, wave;
        for (const auto& part : group.parts) (session.isAudioPart(part) ? wave : midi).add(session.partName(part));
        content.heading = "Glue " + group.trackName + " to audio?";
        content.body = (midi.size() == 1 ? "The MIDI part " + midi[0] + " is" : "The MIDI parts " + midi.joinIntoString(", ") + " are")
                       + " played through " + group.instrument + " and become" + (midi.size() == 1 ? "s" : "") + " audio, together with "
                       + wave.joinIntoString(", ") + ".\nThe result is one audio part. Undo restores "
                       + (group.parts.size() == 2 ? "both parts." : "the parts.");
    }
    else
    {
        // One line per track (board 2, second wording): the hybrid tracks with their instruments, then the audio ones.
        juce::StringArray names, first, second;
        for (const auto& group : groups) if (group.kind != ProjectSession::GlueKind::midi) names.add(group.trackName);
        for (const auto* group : hybrid) first.add(group->trackName + ": the MIDI is played through " + group->instrument);
        for (const auto* group : audio) second.add(group->trackName + ": " + juce::String(static_cast<int>(group->parts.size())) + " audio parts are rendered into one");
        content.heading = "Glue " + names.joinIntoString(", ") + " to audio?";
        content.body = first.joinIntoString("; ") + "." + (second.isEmpty() ? juce::String() : "\n" + second.joinIntoString("; ") + ".");
    }
    content.secondary = "Cancel";
    content.primary = juce::String::fromUTF8("Glue to Audio \xe2\x86\xa9");
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto close = [safe] { juce::MessageManager::callAsync([safe] { if (safe) { safe->glueQuestion.reset(); safe->focusEditor(); } }); };
    glueQuestion = std::make_unique<style::NoticeBox>(content, nullptr,
        [close, safe, parts] { close(); juce::MessageManager::callAsync([safe, parts] { if (safe) safe->runGlue(parts); }); }, close);
    addAndMakeVisible(*glueQuestion);
    glueQuestion->setBounds(getLocalBounds());
    glueQuestion->toFront(true);
    juce::MessageManager::callAsync([safe] { if (safe && safe->glueQuestion && safe->glueQuestion->isShowing()) safe->glueQuestion->grabKeyboardFocus(); });
}
void MainComponent::runGlue(const std::vector<juce::ValueTree>& parts)
{
    if (glueRendering) return;
    const auto groups = session.glueGroups(parts);
    std::vector<juce::String> rendering;
    for (const auto& group : groups) if (group.kind != ProjectSession::GlueKind::midi) rendering.push_back(group.trackName);
    juce::Result result = juce::Result::ok();
    if (rendering.empty()) result = session.glueParts(parts);
    else
    {
        // The render blocks and runs the message loop: the bar covers the window and every command is suspended.
        const juce::ScopedValueSetter<bool> busy(glueRendering, true);
        auto bar = std::make_unique<GlueRenderBar>();
        addAndMakeVisible(*bar);
        bar->setBounds(getLocalBounds());
        bar->toFront(true);
        if (bar->isShowing()) bar->grabKeyboardFocus(); // Escape cancels
        const auto total = static_cast<int>(rendering.size());
        result = session.glueParts(parts, [&](float progress)
        {
            const auto index = std::min(total - 1, static_cast<int>(progress * static_cast<float>(total)));
            bar->setProgress(progress, "Rendering " + rendering[static_cast<size_t>(index)] + juce::String::fromUTF8(" \xc2\xb7 ")
                                       + juce::String(index + 1) + " of " + juce::String(total) + (total == 1 ? " track" : " tracks"));
            return !bar->cancelled;
        });
        bar.reset();
    }
    if (showResult(result)) showStatus("Glued.");
    refresh();
    focusEditor();
}
namespace
{
// D80: File > Render… opens the dialog in its own window, on the last settings (else the first preset, else the
// defaults). Render closes it and runs the render: an overwrite question first when files exist, then the card that
// covers the window while it runs (every command but Cancel Render is suspended) and shows the summary after it.
struct RenderWindow final : juce::DocumentWindow
{
    RenderWindow(const juce::String& title, std::function<void()> close)
        : juce::DocumentWindow(title, palette::surface, juce::DocumentWindow::closeButton), onClose(std::move(close))
    {
        setUsingNativeTitleBar(true);
        setResizable(false, false);
    }
    void closeButtonPressed() override { if (onClose) onClose(); }
    std::function<void()> onClose;
};
}
RenderDialog* MainComponent::renderDialogContent() const
{
    return renderWindow ? dynamic_cast<RenderDialog*>(renderWindow->getContentComponent()) : nullptr;
}
void MainComponent::openRenderDialog()
{
    if (rendering) return;
    if (renderWindow) { renderWindow->toFront(true); return; }
    auto initial = session.lastRenderSettings();
    if (!initial)
    {
        const auto presets = session.renderPresets();
        initial = presets.empty() ? renderExport::Settings() : presets.front().second;
    }
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto close = [safe] { juce::MessageManager::callAsync([safe] { if (safe) { safe->renderWindow.reset(); safe->focusEditor(); } }); };
    auto dialog = std::make_unique<RenderDialog>(session, *initial);
    dialog->onCancel = close;
    dialog->onRender = [safe, close](const renderExport::Settings& settings) {
        close();
        juce::MessageManager::callAsync([safe, settings] { if (safe) safe->runRender(settings); });
    };
    const auto project = session.file() != juce::File() ? session.file().getFileNameWithoutExtension() : juce::String("Untitled");
    renderWindow = std::make_unique<RenderWindow>(juce::String::fromUTF8("Render \xe2\x80\x94 ") + project, close);
    renderWindow->setContentOwned(dialog.release(), true);
    renderWindow->centreAroundComponent(this, renderWindow->getWidth(), renderWindow->getHeight());
    renderWindow->setVisible(true);
    renderWindow->toFront(true);
}
void MainComponent::renderAgain()
{
    if (const auto last = session.lastRenderSettings()) runRender(*last);
}
void MainComponent::runRender(const renderExport::Settings& settings, std::optional<bool> keepBoth)
{
    if (rendering || renderQuestion) return;
    const auto lame = renderExport::lameExecutable(session.lamePath());
    auto plan = session.renderPlan(settings, keepBoth.value_or(false));
    if (plan.empty()) { showStatus("Render: choose a source and a range with something to render.", true); return; }
    juce::Component::SafePointer<MainComponent> safe(this);
    if (!keepBoth)
    {
        juce::StringArray existing;
        for (const auto& f : plan) if (f.file.exists()) existing.add(f.file.getFileName());
        if (!existing.isEmpty())
        {
            // Asked once per render (board 2): Replace all, Keep both (" 2" added), or Cancel.
            style::NoticeContent content;
            content.question = true;
            content.heading = juce::String(existing.size()) + (existing.size() == 1 ? " file already exists in " : " files already exist in ")
                              + session.renderFolder(settings).getFileName() + ".";
            content.body = existing[0] + (existing.size() > 1 ? " and " + juce::String(existing.size() - 1) + (existing.size() == 2 ? " other." : " others.") : juce::String("."))
                           + "\nKeep both adds \" 2\" to the new names.";
            content.cancel = "Cancel";
            content.secondary = "Keep both";
            content.primary = juce::String::fromUTF8("Replace all \xe2\x86\xa9");
            const auto close = [safe] { juce::MessageManager::callAsync([safe] { if (safe) { safe->renderQuestion.reset(); safe->focusEditor(); } }); };
            renderQuestion = std::make_unique<style::NoticeBox>(content,
                [safe, settings] { juce::MessageManager::callAsync([safe, settings] { if (safe) { safe->renderQuestion.reset(); safe->runRender(settings, true); } }); },
                [safe, settings] { juce::MessageManager::callAsync([safe, settings] { if (safe) { safe->renderQuestion.reset(); safe->runRender(settings, false); } }); }, close);
            addAndMakeVisible(*renderQuestion);
            renderQuestion->setBounds(getLocalBounds());
            renderQuestion->toFront(true);
            juce::MessageManager::callAsync([safe] { if (safe && safe->renderQuestion && safe->renderQuestion->isShowing()) safe->renderQuestion->grabKeyboardFocus(); });
            return;
        }
    }
    session.setLastRenderSettings(settings);
    ProjectSession::RenderOutcome outcome;
    juce::Result result = juce::Result::ok();
    {
        // The render blocks and runs the message loop: the card covers the window and every command but Cancel Render
        // is suspended.
        const juce::ScopedValueSetter<bool> busy(rendering, true);
        renderStatus = std::make_unique<RenderStatusView>(plan, settings.realTime);
        addAndMakeVisible(*renderStatus);
        renderStatus->setBounds(getLocalBounds());
        renderStatus->toFront(true);
        if (auto* window = getTopLevelComponent()) window->toFront(true);
        if (renderStatus->isShowing()) renderStatus->grabKeyboardFocus(); // Escape cancels
        result = session.render(settings, plan, lame, [this](const ProjectSession::RenderProgress& p) {
            renderStatus->setProgress(p);
            return !renderStatus->cancelled;
        }, outcome);
    }
    if (result.failed())
    {
        renderStatus.reset();
        const auto finished = static_cast<int>(outcome.files.size());
        if (result.getErrorMessage() == "Render cancelled.")
            showStatus("Render cancelled" + (finished > 0 ? juce::String::fromUTF8(" \xc2\xb7 ") + juce::String(finished) + (finished == 1 ? " file finished." : " files finished.") : juce::String(".")));
        else showResult(result);
        focusEditor();
        return;
    }
    if (settings.importTracks && settings.range != renderExport::RangeKind::markers && !outcome.files.empty())
    {
        juce::Array<juce::File> rendered;
        for (const auto& f : outcome.files) rendered.add(f.file);
        if (const auto imported = session.importAudio(rendered, {}, session.beatAtSeconds(outcome.files.front().start)); imported.failed())
            outcome.warnings.add(imported.getErrorMessage());
    }
    juce::String format = renderExport::formatName(settings.format) + " "
                          + (settings.format == renderExport::Format::mp3 ? juce::String(settings.mp3Kbps) + " kb/s"
                             : settings.bitDepth == 32 ? juce::String("32-bit float") : juce::String(settings.bitDepth) + "-bit")
                          + juce::String::fromUTF8(" \xc2\xb7 ") + juce::String((settings.sampleRate > 0 ? settings.sampleRate : session.engineSampleRate()) / 1000.0, 1) + " kHz";
    if (settings.normalise == renderExport::Normalise::peak) format << juce::String::fromUTF8(" \xc2\xb7 ") << juce::String(settings.peakTarget, 1).replace("-", juce::String::fromUTF8("\xe2\x88\x92")) << (settings.truePeak ? " dBTP" : " dBFS");
    if (settings.normalise == renderExport::Normalise::lufs) format << juce::String::fromUTF8(" \xc2\xb7 ") << juce::String(settings.lufsTarget, 1).replace("-", juce::String::fromUTF8("\xe2\x88\x92")) << " LUFS";
    if (settings.normalise != renderExport::Normalise::off) format << (settings.commonGain ? ", one gain" : ", per file");
    const auto first = outcome.files.empty() ? juce::File() : outcome.files.front().file;
    if (settings.reveal && first.exists()) first.revealToUser();
    renderStatus->showSummary(outcome, format, [first] { if (first.exists()) first.revealToUser(); },
                              [safe] { juce::MessageManager::callAsync([safe] { if (safe) { safe->renderStatus.reset(); safe->focusEditor(); } }); });
    showStatus("Rendered " + juce::String(static_cast<int>(outcome.files.size())) + (outcome.files.size() == 1 ? " file." : " files."));
    refresh();
}
// D81 freeze. The freeze blocks and runs the message loop behind the render card, as a render does.
std::vector<juce::ValueTree> MainComponent::freezeTargets(const juce::ValueTree& clicked) const
{
    const auto& selection = session.selectedTrackIdentities();
    if (clicked.isValid() && std::find(selection.begin(), selection.end(), clicked) == selection.end()) return { clicked };
    if (!selection.empty()) return selection;
    const auto active = clicked.isValid() ? clicked : session.selectedTrackIdentity();
    return active.isValid() ? std::vector<juce::ValueTree> { active } : std::vector<juce::ValueTree> {};
}
juce::ValueTree MainComponent::freezeOwner(const juce::ValueTree& track) const
{
    if (const auto owner = session.outputInstrument(track); owner.isValid()) return owner;
    const auto link = session.trackLink(track);
    return link && link->track.isValid() ? link->track : track;
}
// "Strings, 3 outputs and 4 linked tracks"
juce::String MainComponent::freezeGroupText(const juce::ValueTree& track) const
{
    const auto outputs = static_cast<int>(session.outputChannels(track).size()), linked = static_cast<int>(session.linkedTracks(track).size());
    auto text = session.trackName(track);
    if (outputs > 0) text << (linked > 0 ? ", " : " and ") << outputCountText(outputs);
    if (linked > 0) text << " and " << linkedCountText(linked); // D151
    return text;
}
void MainComponent::freezeTracks(const std::vector<juce::ValueTree>& tracks)
{
    if (rendering || freezeNotice) return;
    std::vector<juce::ValueTree> able;
    juce::StringArray names;
    juce::String refusal;
    for (auto track : tracks)
    {
        // D150, D151: an instrument, its output channels and its linked tracks freeze as one, whichever of them was asked.
        track = freezeOwner(track);
        if (std::find(able.begin(), able.end(), track) != able.end()) continue;
        const auto reason = session.freezeRefusal(track);
        if (reason.isEmpty()) { able.push_back(track); names.add(freezeGroupText(track)); }
        else if (refusal.isEmpty()) refusal = reason;
    }
    juce::String group;
    if (able.size() == 1)
        if (const auto outputs = session.outputChannels(able.front()); !outputs.empty() || !session.linkedTracks(able.front()).empty())
        {
            group = names[0];
            names = { session.trackName(able.front()) };
            for (const auto& output : outputs) names.add(session.trackName(output));
        }
    if (able.empty()) { showStatus(refusal.isNotEmpty() ? refusal : juce::String("Select a track to freeze."), true); return; }
    int frozen = 0;
    juce::Result result = juce::Result::ok();
    {
        const juce::ScopedValueSetter<bool> busy(rendering, true);
        renderStatus = std::make_unique<RenderStatusView>(names, "FREEZE " + juce::String::fromUTF8("\xc2\xb7") + " RENDERING", "Freezing",
                                                          group.isEmpty() ? "Cancel keeps the tracks already frozen; the current one stays live."
                                                                          : "Cancel leaves the instrument and everything it plays live.");
        renderStatus->setTogether(group);
        addAndMakeVisible(*renderStatus);
        renderStatus->setBounds(getLocalBounds());
        renderStatus->toFront(true);
        if (renderStatus->isShowing()) renderStatus->grabKeyboardFocus(); // Escape cancels
        result = session.freezeTracks(able, [this](const ProjectSession::FreezeProgress& p)
        {
            ProjectSession::RenderProgress shown;
            shown.file = p.track; shown.files = p.tracks; shown.fileProgress = p.trackProgress; shown.total = p.total; shown.name = p.name; shown.preparing = p.preparing;
            renderStatus->setProgress(shown);
            return !renderStatus->cancelled;
        }, &frozen);
    }
    renderStatus.reset();
    const auto count = juce::String(frozen) + (frozen == 1 ? " track frozen." : " tracks frozen.");
    if (result.wasOk()) showStatus(count);
    else if (result.getErrorMessage() == "Freeze cancelled.") showStatus("Freeze cancelled" + juce::String::fromUTF8(" \xc2\xb7 ") + count);
    else showResult(result);
    refresh();
    focusEditor();
}
void MainComponent::unfreezeTracks(const std::vector<juce::ValueTree>& tracks)
{
    if (rendering) return;
    std::vector<juce::ValueTree> frozen;
    for (auto track : tracks)
    {
        track = freezeOwner(track);
        if (session.trackFrozen(track) && std::find(frozen.begin(), frozen.end(), track) == frozen.end()) frozen.push_back(track);
    }
    const auto result = session.unfreezeTracks(frozen);
    if (result.failed()) showResult(result);
    else showStatus(juce::String(static_cast<int>(frozen.size())) + (frozen.size() == 1 ? " track unfrozen." : " tracks unfrozen."));
    refresh();
}
MainComponent::DisableTargets MainComponent::disableTargets() const
{
    const auto folder = session.selectedFolder();
    if (folder.isNotEmpty())
    {
        // A selected folder row: no track selected, or only the folder's own bus.
        const auto& selection = session.selectedTrackIdentities();
        const auto bus = session.folder(folder).bus;
        if (selection.empty() || (selection.size() == 1 && bus.isValid() && selection.front() == bus)) return { {}, { folder } };
    }
    return { freezeTargets(), {} };
}
bool MainComponent::canSetDisabled(bool disabled) const
{
    if (rendering || session.isRecording()) return false;
    const auto targets = disableTargets();
    for (const auto& id : targets.folders)
        if (session.folderDisabled(id) != disabled && session.folderDisablingParent(id).isEmpty()) return true;
    for (const auto& track : targets.tracks)
        if (session.disabledOwn(track) != disabled && session.disableRefusal(track).isEmpty()) return true;
    return false;
}
void MainComponent::setTracksDisabled(std::optional<bool> wanted)
{
    if (rendering) return;
    const auto targets = disableTargets();
    // The toggle disables while any target can be disabled; when every one is, it enables them.
    const bool disable = wanted.value_or(canSetDisabled(true));
    if (const auto result = session.setTracksDisabled(targets.tracks, targets.folders, disable); result.failed())
        arrangement.showRefusal(juce::Desktop::getMousePosition(), result.getErrorMessage());
    else showStatus(juce::String(disable ? "Disabled" : "Enabled") + (targets.folders.empty() ? "" : " the folder") + ".");
    refresh();
}
void MainComponent::toggleFreeze(const juce::ValueTree& clicked)
{
    const auto targets = freezeTargets(clicked);
    std::vector<juce::ValueTree> live;
    bool anyFrozen = false;
    for (const auto& track : targets)
    {
        if (session.trackFrozen(track)) anyFrozen = true;
        else if (session.freezeRefusal(track).isEmpty()) live.push_back(track);
    }
    // Live tracks among them freeze; when every one that can be frozen already is, they unfreeze.
    if (!live.empty()) freezeTracks(live);
    else if (anyFrozen) unfreezeTracks(targets);
    else freezeTracks(targets); // says why not
}
ProjectSession::BounceSource MainComponent::bounceSource() const
{
    // From a track's menu the tracks are meant, whatever part is selected.
    if (commandContext() != CommandContext::tracks)
        if (auto parts = session.selectedArrangementParts(); !parts.empty()) return { std::move(parts), {} };
    return { {}, freezeTargets() };
}
bool MainComponent::bounceHasSource() const
{
    const auto source = bounceSource();
    if (!source.parts.empty()) return true;
    for (const auto& track : source.tracks) if (session.canHoldParts(track) && session.trackHasParts(track)) return true;
    return false;
}
BounceDialog* MainComponent::bounceDialogContent() const
{
    return bounceWindow ? dynamic_cast<BounceDialog*>(bounceWindow->getContentComponent()) : nullptr;
}
void MainComponent::openBounceDialog()
{
    if (rendering) return;
    if (bounceWindow) { bounceWindow->toFront(true); return; }
    const auto source = bounceSource();
    // Nothing that any choice could bounce: say why, with no dialog.
    ProjectSession::BounceSettings widest;
    widest.signal = ProjectSession::BounceSignal::instrument;
    if (const auto plan = session.bouncePlan(widest, source); plan.targets.empty()) { refuseBounce(plan); return; }
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto close = [safe] { juce::MessageManager::callAsync([safe] { if (safe) { safe->bounceWindow.reset(); safe->focusEditor(); } }); };
    auto dialog = std::make_unique<BounceDialog>(session.lastBounceSettings().value_or(ProjectSession::BounceSettings()),
                                                 [safe, source](const ProjectSession::BounceSettings& settings)
                                                 { return safe ? safe->session.bouncePlan(settings, source) : ProjectSession::BouncePlan(); });
    dialog->setSize(BounceDialog::width, dialog->preferredHeight());
    dialog->onCancel = close;
    dialog->onBounce = [safe, close, source](const ProjectSession::BounceSettings& settings) {
        close();
        juce::MessageManager::callAsync([safe, settings, source] { if (safe) safe->runBounce(settings, source); });
    };
    dialog->onHeightChanged = [safe] {
        if (auto* content = safe ? safe->bounceDialogContent() : nullptr) safe->bounceWindow->setContentComponentSize(BounceDialog::width, content->preferredHeight());
    };
    bounceWindow = std::make_unique<RenderWindow>("Bounce in Place", close);
    bounceWindow->setContentOwned(dialog.release(), true);
    bounceWindow->centreAroundComponent(this, bounceWindow->getWidth(), bounceWindow->getHeight());
    bounceWindow->setVisible(true);
    bounceWindow->toFront(true);
}
// D150: an instrument with output channels has stems instead; the call-out leads there.
void MainComponent::refuseBounce(const ProjectSession::BouncePlan& plan)
{
    const auto pointer = juce::Desktop::getMousePosition();
    if (!plan.outputsOf.isValid()) { arrangement.showRefusal(pointer, plan.refusal); return; }
    auto view = plan.linked.isNotEmpty() ? OutputsBounceView::forLinked(plan.linked, session.trackName(plan.outputsOf)) // D151
        : std::make_unique<OutputsBounceView>(session.trackName(plan.outputsOf), static_cast<int>(session.outputChannels(plan.outputsOf).size()));
    juce::Component::SafePointer<MainComponent> safe(this);
    view->onRender = [safe] { if (safe) safe->openRenderDialog(); };
    auto& box = juce::CallOutBox::launchAsynchronously(std::move(view), juce::Rectangle<int>(1, 1).withPosition(pointer), nullptr);
    box.setLookAndFeel(&look);
    showStatus(plan.refusal, true);
}
void MainComponent::bounceAgain()
{
    if (const auto last = session.lastBounceSettings()) runBounce(*last, bounceSource());
}
void MainComponent::runBounce(const ProjectSession::BounceSettings& settings, const ProjectSession::BounceSource& source)
{
    if (rendering) return;
    const auto plan = session.bouncePlan(settings, source);
    if (plan.targets.empty()) { refuseBounce(plan); return; }
    juce::StringArray names;
    for (const auto& target : plan.targets) names.add(target.trackName + juce::String::fromUTF8(" \xc2\xb7 ") + target.name);
    int parts = 0, tracks = 0;
    juce::Result result = juce::Result::ok();
    {
        const juce::ScopedValueSetter<bool> busy(rendering, true);
        renderStatus = std::make_unique<RenderStatusView>(names, "BOUNCE " + juce::String::fromUTF8("\xc2\xb7") + " RENDERING", "Bouncing",
                                                          "Cancel leaves the project as it was; no file is kept.");
        addAndMakeVisible(*renderStatus);
        renderStatus->setBounds(getLocalBounds());
        renderStatus->toFront(true);
        if (renderStatus->isShowing()) renderStatus->grabKeyboardFocus(); // Escape cancels
        result = session.bounceInPlace(settings, source, [this](const ProjectSession::BounceProgress& p)
        {
            ProjectSession::RenderProgress shown;
            shown.file = p.part; shown.files = p.parts; shown.fileProgress = p.partProgress; shown.total = p.total; shown.name = p.name; shown.preparing = p.preparing;
            renderStatus->setProgress(shown);
            return !renderStatus->cancelled;
        }, &parts, &tracks);
    }
    renderStatus.reset();
    if (result.wasOk())
        showStatus("Bounced " + juce::String(parts) + (parts == 1 ? " part" : " parts")
                   + (settings.newTrack ? " to " + juce::String(tracks) + (tracks == 1 ? " new track." : " new tracks.") : juce::String(" in place.")));
    else if (result.getErrorMessage() == "Bounce cancelled.") showStatus("Bounce cancelled.");
    else showResult(result);
    refresh();
    focusEditor();
}
bool MainComponent::canMergeSelection() const
{
    const auto& tracks = session.selectedTrackIdentities();
    return tracks.size() == 2 && trackKind::isAudio(tracks[0]) && trackKind::isAudio(tracks[1]);
}
void MainComponent::openMergeDialog()
{
    if (rendering) return;
    if (mergeWindow) { mergeWindow->toFront(true); return; }
    const auto tracks = session.selectedTrackIdentities();
    const auto plan = session.mergePlan(tracks);
    if (plan.refusal.isNotEmpty()) { arrangement.showRefusal(juce::Desktop::getMousePosition(), plan.refusal); return; }
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto close = [safe] { juce::MessageManager::callAsync([safe] { if (safe) { safe->mergeWindow.reset(); safe->focusEditor(); } }); };
    auto dialog = std::make_unique<MergeDialog>(plan, session.lastMergeSwap());
    dialog->onCancel = close;
    dialog->onMerge = [safe, close, tracks](bool swap) {
        close();
        juce::MessageManager::callAsync([safe, tracks, swap] { if (safe) safe->runMerge(tracks, swap); });
    };
    mergeWindow = std::make_unique<RenderWindow>("Merge Mono Tracks to Stereo", close);
    mergeWindow->setContentOwned(dialog.release(), true);
    mergeWindow->centreAroundComponent(this, mergeWindow->getWidth(), mergeWindow->getHeight());
    mergeWindow->setVisible(true);
    mergeWindow->toFront(true);
}
void MainComponent::runMerge(const std::vector<juce::ValueTree>& tracks, bool swap)
{
    if (rendering) return;
    const auto plan = session.mergePlan(tracks);
    if (plan.refusal.isNotEmpty()) { arrangement.showRefusal(juce::Desktop::getMousePosition(), plan.refusal); return; }
    session.setLastMergeSwap(swap);
    const auto name = plan.upperName + " + " + plan.lowerName;
    juce::Result result = juce::Result::ok();
    {
        const juce::ScopedValueSetter<bool> busy(rendering, true);
        renderStatus = std::make_unique<RenderStatusView>(juce::StringArray { name }, "MERGE " + juce::String::fromUTF8("\xc2\xb7") + " RENDERING", "Merging",
                                                          "Cancel leaves the project as it was; no file is kept.");
        addAndMakeVisible(*renderStatus);
        renderStatus->setBounds(getLocalBounds());
        renderStatus->toFront(true);
        if (renderStatus->isShowing()) renderStatus->grabKeyboardFocus(); // Escape cancels
        result = session.mergeMonoTracks(tracks, swap, [this, name](float p)
        {
            ProjectSession::RenderProgress shown;
            shown.files = 1; shown.fileProgress = p; shown.total = p; shown.name = name;
            renderStatus->setProgress(shown);
            return !renderStatus->cancelled;
        });
    }
    renderStatus.reset();
    if (result.wasOk()) showStatus("Merged to stereo: " + name + ".");
    else if (result.getErrorMessage() == "Merge cancelled.") showStatus("Merge cancelled.");
    else showResult(result);
    refresh();
    focusEditor();
}
bool MainComponent::canResampleSelection() const
{
    const auto master = session.masterTrackIdentity();
    const auto& tracks = session.selectedTrackIdentities();
    return std::any_of(tracks.begin(), tracks.end(), [&](const auto& track) { return track != master && !session.isLinkedTrack(track); });
}
void MainComponent::openResampleDialog()
{
    if (rendering) return;
    if (resampleWindow) { resampleWindow->toFront(true); return; }
    const auto tracks = session.selectedTrackIdentities();
    const auto last = session.lastResampleSettings();
    const auto plan = session.resamplePlan(tracks, last.range);
    if (plan.refusal.isNotEmpty()) { arrangement.showRefusal(juce::Desktop::getMousePosition(), plan.refusal); return; }
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto close = [safe] { juce::MessageManager::callAsync([safe] { if (safe) { safe->resampleWindow.reset(); safe->focusEditor(); } }); };
    auto dialog = std::make_unique<ResampleDialog>(plan, last);
    dialog->onCancel = close;
    dialog->onResample = [safe, close, tracks](const ProjectSession::ResampleSettings& settings) {
        close();
        juce::MessageManager::callAsync([safe, tracks, settings] { if (safe) safe->runResample(tracks, settings); });
    };
    resampleWindow = std::make_unique<RenderWindow>("Resample Selected Tracks", close);
    resampleWindow->setContentOwned(dialog.release(), true);
    resampleWindow->centreAroundComponent(this, resampleWindow->getWidth(), resampleWindow->getHeight());
    resampleWindow->setVisible(true);
    resampleWindow->toFront(true);
}
void MainComponent::runResample(const std::vector<juce::ValueTree>& tracks, const ProjectSession::ResampleSettings& settings)
{
    if (rendering) return;
    const auto plan = session.resamplePlan(tracks);
    if (plan.refusal.isNotEmpty()) { arrangement.showRefusal(juce::Desktop::getMousePosition(), plan.refusal); return; }
    session.setLastResampleSettings(settings);
    juce::StringArray names;
    for (const auto& track : plan.tracks) names.add(session.trackName(track));
    juce::Result result = juce::Result::ok();
    {
        const juce::ScopedValueSetter<bool> busy(rendering, true);
        renderStatus = std::make_unique<RenderStatusView>(names, "RESAMPLE " + juce::String::fromUTF8("\xc2\xb7")
                                                          + (settings.online ? " RECORDING" : " RENDERING"), "Resampling",
                                                          "Cancel leaves the project as it was; no file is kept.");
        addAndMakeVisible(*renderStatus);
        renderStatus->setBounds(getLocalBounds());
        renderStatus->toFront(true);
        if (renderStatus->isShowing()) renderStatus->grabKeyboardFocus(); // Escape cancels
        result = session.resample(tracks, settings, [this](const ProjectSession::RenderProgress& progress)
        {
            renderStatus->setProgress(progress);
            return !renderStatus->cancelled;
        });
    }
    renderStatus.reset();
    if (result.wasOk()) showStatus("Resampled: " + names.joinIntoString(", ") + ".");
    else if (result.getErrorMessage().endsWith("cancelled.")) showStatus("Resample cancelled.");
    else showResult(result);
    refresh();
    focusEditor();
}
void MainComponent::pollFreezes()
{
    if (rendering || freezeNotice || quarantineNotice || missingAudioNotice || loadingView != nullptr
        || juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown()) return;
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto close = [safe] { juce::MessageManager::callAsync([safe] { if (safe) { safe->freezeNotice.reset(); safe->focusEditor(); } }); };
    const auto show = [this, safe](std::unique_ptr<style::NoticeBox> box)
    {
        freezeNotice = std::move(box);
        addAndMakeVisible(*freezeNotice);
        freezeNotice->setBounds(getLocalBounds());
        freezeNotice->toFront(true);
        juce::MessageManager::callAsync([safe] { if (safe && safe->freezeNotice && safe->freezeNotice->isShowing()) safe->freezeNotice->grabKeyboardFocus(); });
    };
    if (const auto missing = session.takeMissingFreezes(); !missing.empty())
    {
        style::NoticeContent content;
        const auto count = static_cast<int>(missing.size());
        content.title = "Frozen audio missing";
        content.heading = juce::String(count) + (count == 1 ? " frozen track was unfrozen" : " frozen tracks were unfrozen");
        content.body = juce::String(count == 1 ? "Its" : "Their") + " frozen audio could not be found, so " + (count == 1 ? "its" : "their")
                       + " plugins were loaded again.\nNothing in the track changed; freeze it again when you want.";
        content.captions = { "Track", "File", "Last location" };
        for (const auto& entry : missing) content.rows.push_back({ entry.track, entry.file, "Frozen/ in this project" });
        content.primary = juce::String::fromUTF8("OK \xe2\x86\xa9");
        show(std::make_unique<style::NoticeBox>(std::move(content), nullptr, close, close));
        showStatus(content.heading + ".", true);
        refresh();
        return;
    }
    const auto stale = session.takeNewlyStaleFreezes();
    if (stale.empty()) return;
    juce::StringArray names;
    for (const auto& track : stale) names.add(session.trackName(track));
    const auto one = stale.size() == 1;
    style::NoticeContent content;
    content.question = true;
    content.heading = one ? names[0] + " no longer matches the project" : juce::String(static_cast<int>(stale.size())) + " frozen tracks no longer match the project";
    content.body = session.freezeStaleCause(stale) + (one ? " Its" : " Their") + " frozen audio plays as it was until " + (one ? "it is" : "they are") + " frozen again."
                   + (one ? juce::String() : "\n" + names.joinIntoString(", "));
    content.cancel = "Later";
    content.secondary = "Unfreeze";
    content.primary = juce::String::fromUTF8("Refreeze now \xe2\x86\xa9");
    show(std::make_unique<style::NoticeBox>(std::move(content),
        [safe, stale] { juce::MessageManager::callAsync([safe, stale] { if (safe) { safe->freezeNotice.reset(); safe->unfreezeTracks(stale); safe->focusEditor(); } }); },
        [safe, stale] { juce::MessageManager::callAsync([safe, stale] { if (safe) { safe->freezeNotice.reset(); safe->freezeTracks(stale); } }); }, close));
    refresh();
}
// Reverse, Normalise and Strip Silence work on the audio file: an ARA part among the selection is rendered
// first, after a question (board 4 of the D87 mockup).
void MainComponent::afterAraRender(const juce::String& verb, const juce::String& reason, const juce::String& outcome, std::function<void()> then)
{
    std::vector<juce::ValueTree> ara;
    for (const auto& part : session.selectedArrangementParts()) if (session.isAraPart(part)) ara.push_back(part);
    if (ara.empty()) { then(); return; }
    for (const auto& part : ara)
        if (!session.canRenderAra({ part }))
        {
            const auto view = session.audioPart(part);
            showStatus(session.partName(part) + ": " + (view ? view->araPlugin + " " + view->araProblem : juce::String("its ARA plugin is unavailable"))
                       + ". Remove ARA from the part first.", true);
            return;
        }
    const auto view = session.audioPart(ara.front());
    const auto plugin = view ? view->araPlugin : juce::String("the plugin");
    style::NoticeContent content;
    content.question = true;
    content.heading = "Render ARA edits first?";
    content.body = reason + " Rendering writes " + plugin + "'s edits into a new file in the project, then " + outcome + ".";
    content.secondary = "Cancel";
    content.primary = "Render and " + verb + juce::String::fromUTF8(" \xe2\x86\xa9");
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto close = [safe] { juce::MessageManager::callAsync([safe] { if (safe) { safe->araQuestion.reset(); safe->araPanel.setCovered(false); safe->focusEditor(); } }); };
    const auto render = [safe, ara, then] { if (safe && safe->renderAraParts(ara)) then(); };
    araPanel.setCovered(true); // the plugin's native view would sit above the question
    araQuestion = std::make_unique<style::NoticeBox>(content, nullptr, [close, render] { close(); juce::MessageManager::callAsync(render); }, close);
    addAndMakeVisible(*araQuestion);
    araQuestion->setBounds(getLocalBounds());
    araQuestion->toFront(true);
    // After the command's own focus move: Return and Escape belong to the question while it shows.
    juce::MessageManager::callAsync([safe] { if (safe && safe->araQuestion && safe->araQuestion->isShowing()) safe->araQuestion->grabKeyboardFocus(); });
}
}
