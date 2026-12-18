#include "ProjectSession.h"
#include "PluginQuarantine.h"
#include "AudioGuard.h"

namespace te = tracktion;
namespace composer
{
std::vector<te::Plugin*> serialInserts(te::AudioTrack&); // ProjectSession.cpp
namespace
{
const juce::String dot = juce::String::fromUTF8(" \xc2\xb7 ");

// Every hosted plugin of the project with the place the composer knows it by.
template <typename Visit>
void visitHosted(te::Edit& edit, const std::function<te::Plugin*(te::AudioTrack*)>& instrumentSlot, Visit&& visit)
{
    for (auto* track : channelTracks(edit))
    {
        auto* instrument = instrumentSlot(track);
        const auto inserts = serialInserts(*track);
        for (auto* plugin : track->pluginList)
        {
            auto* external = dynamic_cast<te::ExternalPlugin*>(plugin);
            if (external == nullptr) continue;
            int number = 1;
            if (plugin != instrument)
                for (size_t i = 0; i < inserts.size(); ++i)
                    if (inserts[i] == plugin) number = static_cast<int>(i) + (instrument != nullptr ? 2 : 1);
            visit(*external, track->getName() + dot + "FX " + juce::String(number));
        }
    }
    for (auto* plugin : edit.getMasterPluginList())
        if (auto* external = dynamic_cast<te::ExternalPlugin*>(plugin)) visit(*external, juce::String("Master"));
    for (auto* rack : edit.getRackList().getTypes())
        for (auto* plugin : rack->getPlugins())
            if (auto* external = dynamic_cast<te::ExternalPlugin*>(plugin)) visit(*external, "Rack " + rack->rackName.get());
}
}

std::vector<ProjectSession::QuarantinedPlugin> ProjectSession::quarantinedPlugins() const
{
    std::vector<QuarantinedPlugin> result;
    for (const auto& entry : quarantine->entries())
        result.push_back({ entry.id, entry.name, entry.format, entry.reason, entry.since });
    return result;
}
std::vector<ProjectSession::QuarantinedSlot> ProjectSession::quarantinedSlots() const
{
    std::vector<QuarantinedSlot> result;
    visitHosted(*edit, [this](te::AudioTrack* track) { return instrumentSlot(track); },
        [&](te::ExternalPlugin& plugin, const juce::String& place)
        {
            if (const auto reason = quarantine->reason(plugin.getIdentifierString()); reason.isNotEmpty())
                result.push_back({ plugin.getName(), place, reason });
        });
    return result;
}
juce::String ProjectSession::quarantineReason(const juce::String& pluginIdentifier) const
{
    return pluginIdentifier.isEmpty() ? juce::String() : quarantine->reason(pluginIdentifier);
}
juce::String ProjectSession::effectPluginIdentifier(int slot, const juce::ValueTree& identity) const
{
    auto* track = resolveTrack(identity);
    if (track == nullptr) return {};
    const auto inserts = serialInserts(*track);
    if (!juce::isPositiveAndBelow(slot, static_cast<int>(inserts.size()))) return {};
    auto* external = dynamic_cast<te::ExternalPlugin*>(inserts[static_cast<size_t>(slot)]);
    return external != nullptr ? external->getIdentifierString() : juce::String();
}
juce::String ProjectSession::instrumentPluginIdentifier(const juce::ValueTree& identity) const
{
    auto* external = instrument(resolveTrack(identity));
    return external != nullptr ? external->getIdentifierString() : juce::String();
}
juce::String ProjectSession::slotQuarantine(int slot, const juce::ValueTree& identity) const
{
    return quarantineReason(slot < 0 ? instrumentPluginIdentifier(identity) : effectPluginIdentifier(slot, identity));
}
juce::String ProjectSession::quarantineMessage(const juce::String& plugin, const juce::String& reason)
{
    return plugin + " is quarantined: " + reason.substring(0, 1).toLowerCase() + reason.substring(1)
        + ". Its settings are kept. Right-click to retry or release.";
}
juce::String ProjectSession::pluginDisplayName(const juce::String& pluginIdentifier) const
{
    for (const auto& entry : quarantine->entries())
        if (entry.id == pluginIdentifier) return entry.name;
    juce::String name;
    visitHosted(*edit, [this](te::AudioTrack* track) { return instrumentSlot(track); },
        [&](te::ExternalPlugin& plugin, const juce::String&)
        { if (name.isEmpty() && plugin.getIdentifierString() == pluginIdentifier) name = plugin.getName(); });
    return name;
}

juce::Result ProjectSession::quarantinePlugin(const juce::String& pluginIdentifier)
{
    if (pluginIdentifier.isEmpty()) return juce::Result::fail("Choose a hosted plugin to quarantine.");
    if (quarantine->contains(pluginIdentifier)) return juce::Result::fail("This plugin is already quarantined.");
    std::vector<te::ExternalPlugin::Ptr> slots;
    visitHosted(*edit, [this](te::AudioTrack* track) { return instrumentSlot(track); },
        [&](te::ExternalPlugin& plugin, const juce::String&)
        { if (plugin.getIdentifierString() == pluginIdentifier) slots.push_back(&plugin); });
    // D87: an ARA plugin lives in no slot; its parts use it.
    juce::PluginDescription araUse;
    for (auto* track : channelTracks(*edit))
        for (auto* item : track->getClips())
            if (auto* wave = dynamic_cast<te::WaveAudioClip*>(item); wave != nullptr && wave->isUsingARA()
                && wave->araPluginDescription.get().createIdentifierString() == pluginIdentifier)
                araUse = wave->araPluginDescription.get();
    if (slots.empty() && araUse.name.isEmpty()) return juce::Result::fail("The plugin is not in this project.");
    stop();
    // Tracktion's forceFullReinitialise dereferences the instance of a plugin it once prepared, so the
    // instances go with no graph holding them: an initialise without an instance clears that mark.
    edit->getTransport().freePlaybackContext();
    for (auto& plugin : slots)
        if (!plugin->baseClassNeedsInitialising())
        {
            allocatePlayback();
            return juce::Result::fail("The plugin is in use by a render; try again when it has finished.");
        }
    // The slots keep what the plugin holds now.
    for (auto& plugin : slots)
    {
        plugin->windowState->closeWindowExplicitly();
        plugin->flushPluginStateToValueTree();
    }
    const auto& named = slots.empty() ? araUse : slots.front()->desc;
    quarantine->add({ pluginIdentifier, named.name, named.pluginFormatName,
                      PluginQuarantine::byHand, juce::Time::getCurrentTime() });
    auto& device = engine->getDeviceManager();
    for (auto& plugin : slots)
    {
        plugin->setProcessingEnabled(false); // deletes the instance
        plugin->baseClassInitialise({ te::TimePosition(), device.getSampleRate(), device.getBlockSize() });
        plugin->baseClassDeinitialise();
        plugin->setProcessingEnabled(true); // disabled now: no instance is created
    }
    reconcileAra(); // D87: its ARA parts play their original file
    allocatePlayback();
    edit->restartPlayback();
    return juce::Result::ok();
}
juce::Result ProjectSession::releaseQuarantinedPlugin(const juce::String& pluginIdentifier)
{
    if (!quarantine->remove(pluginIdentifier)) return juce::Result::fail("This plugin is not quarantined.");
    stop();
    visitHosted(*edit, [this](te::AudioTrack* track) { return instrumentSlot(track); },
        [&](te::ExternalPlugin& plugin, const juce::String&)
        { if (plugin.getIdentifierString() == pluginIdentifier && plugin.getAudioPluginInstance() == nullptr) plugin.forceFullReinitialise(); });
    quarantine->settle();
    reconcileAra(); // D87: its ARA parts are live again
    edit->restartPlayback();
    return quarantine->contains(pluginIdentifier)
        ? juce::Result::fail(pluginDisplayName(pluginIdentifier) + " failed to load again and stays quarantined.")
        : juce::Result::ok();
}
juce::Result ProjectSession::retryQuarantinedPlugin(const juce::String& pluginIdentifier)
{
    const auto before = quarantine->entries();
    const auto found = std::find_if(before.begin(), before.end(), [&](const auto& e) { return e.id == pluginIdentifier; });
    if (found == before.end()) return juce::Result::fail("This plugin is not quarantined.");
    // Retry needs a slot to load into: its instance is created under the guard's marker, so a plugin
    // that takes the app down is quarantined again at the next launch.
    te::ExternalPlugin::Ptr slot;
    visitHosted(*edit, [this](te::AudioTrack* track) { return instrumentSlot(track); },
        [&](te::ExternalPlugin& plugin, const juce::String&)
        { if (slot == nullptr && plugin.getIdentifierString() == pluginIdentifier) slot = &plugin; });
    if (slot == nullptr)
        return juce::Result::fail(found->name + " is not used in this project. Open a project that uses it to retry, or release it.");
    stop();
    quarantine->remove(pluginIdentifier);
    slot->forceFullReinitialise();
    quarantine->settle();
    if (slot->getAudioPluginInstance() == nullptr && !quarantine->contains(pluginIdentifier)) quarantine->add(*found);
    if (quarantine->contains(pluginIdentifier))
        return juce::Result::fail(found->name + " failed to load again and stays quarantined.");
    // It loads: every other slot of the open project gets its instance back.
    visitHosted(*edit, [this](te::AudioTrack* track) { return instrumentSlot(track); },
        [&](te::ExternalPlugin& plugin, const juce::String&)
        { if (plugin.getIdentifierString() == pluginIdentifier && plugin.getAudioPluginInstance() == nullptr) plugin.forceFullReinitialise(); });
    quarantine->settle();
    reconcileAra();
    edit->restartPlayback();
    return juce::Result::ok();
}
void ProjectSession::settlePluginLoads() { quarantine->settle(); }

juce::String ProjectSession::takeInvalidAudioNotice()
{
    const auto count = audioGuard::faultCount.load(std::memory_order_acquire);
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (count == invalidAudioSeen || now - invalidAudioShownMs < 5000.0) return {};
    invalidAudioSeen = count;
    invalidAudioShownMs = now;
    const auto source = audioGuard::lastSource.load(std::memory_order_relaxed);
    juce::String who = "The audio output";
    if (source != audioGuard::deviceOutput && edit != nullptr)
        if (auto plugin = te::findPluginForID(*edit, te::EditItemID::fromRawID(source)))
            who = plugin->getName() + (plugin->getOwnerTrack() != nullptr ? " on " + plugin->getOwnerTrack()->getName() : juce::String());
    return who + " produced invalid audio (NaN or infinity); it was replaced by silence.";
}
}
