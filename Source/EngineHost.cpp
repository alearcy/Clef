#include "EngineHost.h"
#include "ProjectSession.h"
#include "AppClipboard.h"
#include "InterfaceScale.h"
#include "PluginWindow.h"
#include "PluginQuarantine.h"
#include "PluginScanGuard.h"
#include "ChannelMutePlugin.h"
#include "InputTrimPlugin.h"
#include "MasterMonoPlugin.h"
#include "RenderTapPlugin.h"
#include "PartGainPlugin.h"
#include "PlaybackSequenceCache.h"
#include "RackModulatorNodes.h"
#include "StereoWidthPlugin.h"
#include "BuiltinEqPlugin.h"
#include "BuiltinCompressorPlugin.h"
#include "BuiltinIrLoaderPlugin.h"
#include <ComposerStyle.h>
#include <stdexcept>
#include "ProjectSessionHelpers.h"

namespace te = tracktion;
namespace composer
{
namespace
{
struct EditorStorage : te::PropertyStorage
{
    explicit EditorStorage(juce::File directory) : PropertyStorage("ComposerDAW"), root(std::move(directory))
    {
        const auto result = root.createDirectory();
        if (result.failed())
            throw std::runtime_error(result.getErrorMessage().toStdString());
    }
    juce::File getAppPrefsFolder() override { return root; }
    juce::File getAppCacheFolder() override { return root; }
    juce::File root;
};

// D58: a host header bar above the plugin's untouched editor; the content follows the editor's size.
// D145: in a window at the plugin's own size the header alone takes the interface scale.
class HeaderedEditor final : public juce::Component, public interfaceScale::Dependent, private juce::ComponentListener
{
public:
    HeaderedEditor(std::unique_ptr<juce::Component> top, std::unique_ptr<juce::Component> body, bool windowAtOwnSize)
        : header(std::move(top)), editor(std::move(body)), ownSize(windowAtOwnSize)
    {
        addAndMakeVisible(*header);
        addAndMakeVisible(*editor);
        editor->addComponentListener(this);
        follow();
    }
    ~HeaderedEditor() override { editor->removeComponentListener(this); }
    void resized() override
    {
        const float scale = headerScale();
        const int height = headerHeight();
        header->setTransform(juce::AffineTransform::scale(scale));
        header->setBounds(0, 0, juce::roundToInt(static_cast<float>(getWidth()) / scale), baseHeight);
        // A resizable editor (the plugin says so) fills what the window gives it; the others keep their size.
        if (editor->getWidth() != getWidth() || editor->getHeight() != getHeight() - height)
            editor->setBounds(0, height, getWidth(), getHeight() - height);
        else editor->setTopLeftPosition(0, height);
    }
    void interfaceScaleChanged() override { if (ownSize) follow(); }
    std::unique_ptr<juce::Component> header, editor;
private:
    static constexpr int baseHeight = 28;
    float headerScale() const { return ownSize ? juce::Desktop::getInstance().getGlobalScaleFactor() : 1.0f; }
    int headerHeight() const { return juce::roundToInt(baseHeight * headerScale()); }
    void follow() { setSize(juce::jmax(editor->getWidth(), juce::roundToInt(320 * headerScale())), editor->getHeight() + headerHeight()); }
    void componentMovedOrResized(juce::Component&, bool, bool resizedNow) override { if (resizedNow) follow(); }
    const bool ownSize;
};

class InstrumentWindow : public PluginWindow
{
public:
    InstrumentWindow(te::Plugin& p, std::function<bool(const juce::KeyPress&)> forwardKey,
                     std::unique_ptr<juce::Component> header)
        // Clef's own effects (EQ, compressor, IR Loader) are Clef's interface and follow its scale.
        : PluginWindow(p.getName(), style::colours::background, std::move(forwardKey),
                       dynamic_cast<te::ExternalPlugin*>(&p) != nullptr ? Size::ownSize : Size::followsInterfaceScale), plugin(p)
    {
        std::unique_ptr<juce::Component> editor = p.createEditor();
        if (!editor)
            if (auto* external = dynamic_cast<te::ExternalPlugin*>(&p))
                if (auto* instance = external->getAudioPluginInstance())
                    editor = std::make_unique<juce::GenericAudioProcessorEditor>(*instance);
        // A plugin whose editor accepts a resize (Melodyne, RePitch and VocAlign do) gets a window to drag, held to
        // the sizes the plugin's own editor accepts.
        // A VST3 that resizes its own view (IK Multimedia's do, from a handle in the editor) fights a resizable host
        // window: it opens shrunk and jumps to the top of the screen when a parameter changes. Those windows follow
        // the plugin instead; ARA plugins keep the drag.
        auto* external = dynamic_cast<te::ExternalPlugin*>(&p);
        const bool vst3 = external != nullptr && external->desc.pluginFormatName == "VST3" && !external->desc.hasARAExtension;
        auto* editorComponent = dynamic_cast<te::Plugin::EditorComponent*>(editor.get());
        const bool resizable = editorComponent != nullptr
            && (editorComponent->allowWindowResizing() || (!vst3 && editorComponent->isEditorResizable()));
        auto* constrainer = resizable ? editorComponent->getBoundsConstrainer() : nullptr;
        if (editor && header) setContentOwned(new HeaderedEditor(std::move(header), std::move(editor), external != nullptr), true);
        else if (editor) setContentOwned(editor.release(), true);
        if (resizable)
        {
            setResizable(true, false);
            if (constrainer != nullptr) setConstrainer(constrainer);
            else limitSize(240, 160, 8192, 8192);
        }
        centreOnDisplay(getWidth(), getHeight());
        setVisible(true);
    }
    ~InstrumentWindow() override { setConstrainer(nullptr); clearContentComponent(); }
    void closeButtonPressed() override { plugin.windowState->closeWindowExplicitly(); }
    // The header learns it is frontmost, so "Plugin: Sidechain…" commands act on this window.
    void activeWindowStatusChanged() override
    {
        if (isActiveWindow())
            if (auto* content = dynamic_cast<HeaderedEditor*>(getContentComponent()))
                content->header->postCommandMessage(1);
    }

private:
    te::Plugin& plugin;
};
struct EditorUI : te::UIBehaviour
{
    explicit EditorUI(std::shared_ptr<EngineHooks> h) : hooks(std::move(h)) {}
    // Shared with the windows it creates, so a plugin window outliving a hook reset never dangles.
    std::shared_ptr<EngineHooks> hooks;
    std::unique_ptr<juce::Component> createPluginWindow(te::PluginWindowState& state) override
    {
        if (auto* window = dynamic_cast<te::Plugin::WindowState*>(&state))
        {
            if (hooks->shown) hooks->shown(window->plugin);
            if (hooks->embed) if (auto embedded = hooks->embed(window->plugin)) return embedded;
            const auto forward = hooks;
            return std::make_unique<InstrumentWindow>(window->plugin,
                [forward](const juce::KeyPress& press) { return forward->key && forward->key(press); },
                hooks->header ? hooks->header(window->plugin.state) : nullptr);
        }
        return {};
    }
};

struct EditorBehaviour : te::EngineBehaviour
{
    explicit EditorBehaviour(std::shared_ptr<EngineHooks> h) : hooks(std::move(h)) {}
    std::shared_ptr<EngineHooks> hooks;
    bool autoInitialiseDeviceManager() override { return false; }
    bool addSystemAudioIODeviceTypes() override { return true; }
    bool lengthOfOneBeatDependsOnTimeSignature() override { return false; }
    bool shouldOpenAudioInputByDefault() override { return false; }
    // VST/AU scans run in App.cpp's --PluginScan child: a plugin that crashes or tears down off the
    // message thread (Magic7 VST3) takes down the child, not the composer's session.
    bool canScanPluginsOutOfProcess() override { return true; }
    // D88: a quarantined plugin is Tracktion's disabled plugin (no instance, state kept, its graph
    // node passes its input on); every other load goes through the load guard.
    PluginQuarantine* quarantine = nullptr;
    bool isPluginDisabled(const juce::String& id) override { return quarantine != nullptr && quarantine->contains(id); }
    bool shouldLoadPlugin(te::ExternalPlugin& plugin) override
    {
        if (!te::EngineBehaviour::shouldLoadPlugin(plugin)) return false;
        if (quarantine != nullptr && !quarantine->contains(plugin.getIdentifierString())) quarantine->willLoad(plugin);
        return true;
    }
    void doAdditionalInitialisation(te::ExternalPlugin& plugin) override { if (quarantine != nullptr) quarantine->didCreate(plugin); }
    // D106: a recorded take's file, in the package's Audio/ folder (the session decides the name).
    juce::File getFileForNewAudioRecording(te::Track& track, const juce::String& extension) override
    {
        return hooks->recordingFile ? hooks->recordingFile(track, extension) : juce::File();
    }
    // A muted or not-soloed track keeps processing its plugins (the track output stays silent): a sampler such as
    // Kontakt only initialises its instrument while it is processed, and a mute or solo must not change what loads.
    bool shouldProcessMutedTracks() override { return true; }
    // D58: a muted source keeps feeding its sidechains; every other send stays silent while muted.
    bool shouldProcessAuxSendWhenTrackIsMuted(te::AuxSendPlugin& send) override { return sidechain::tagged(send.state); }
    // D28: controller segments ramp (and bend) in every sequence Tracktion builds to play or export a clip.
    juce::MidiMessageSequence createPlaybackMidiSequence(const te::MidiList& list, te::MidiClip& clip, te::MidiList::TimeBase timeBase, bool mpe) override
    {
        return sequences.get(list, clip, timeBase, mpe, [&]
            { return controller::withRamps(list, clip, timeBase, te::MidiList::createDefaultPlaybackMidiSequence(list, clip, timeBase, mpe)); });
    }
    PlaybackSequenceCache sequences; // F07
    // D25 input trim is a project-local channel stage, not a bundled effect: Tracktion asks the
    // host behaviour for the plugin type it does not know, and the saved state round-trips.
    te::Plugin::Ptr createCustomPlugin(te::PluginCreationInfo info) override
    {
        const auto type = info.state[te::IDs::type].toString();
        if (type == inputTrim::xmlTypeName)
            return new inputTrim::InputTrimPlugin(std::move(info));
        if (type == stereoWidth::xmlTypeName)
            return new stereoWidth::StereoWidthPlugin(std::move(info));
        if (type == partGain::xmlTypeName)
            return new partGain::PartGainPlugin(std::move(info));
        if (type == channelMute::xmlTypeName)
            return new channelMute::ChannelMutePlugin(std::move(info));
        if (type == masterMono::xmlTypeName)
            return new masterMono::MasterMonoPlugin(std::move(info));
        if (type == renderTap::xmlTypeName)
            return new renderTap::RenderTapPlugin(std::move(info));
        // D139-D141: Clef's own effects.
        if (type == builtinFx::equalizerType)
            return new builtinFx::EqualizerPlugin(std::move(info));
        if (type == builtinFx::compressorType)
            return new builtinFx::CompressorPlugin(std::move(info));
        if (type == builtinFx::irLoaderType)
            return new builtinFx::IrLoaderPlugin(std::move(info));
        if (rackNode::isModulatorType(type) || type == rackNode::morphType)
            return rackNode::createModulator(type, std::move(info));
        if (rackNode::isNativeType(type))
            return rackNode::create(type, std::move(info));
        return {};
    }
};
}

EngineHost::EngineHost(const juce::File& settingsDirectory) : hooks(std::make_shared<EngineHooks>())
{
    auto behaviour = std::make_unique<EditorBehaviour>(hooks);
    auto* installed = behaviour.get();
    engine = std::make_unique<te::Engine>(std::make_unique<EditorStorage>(settingsDirectory),
                                          std::make_unique<EditorUI>(hooks), std::move(behaviour));
    pluginScan::installOutOfProcessScanner(*engine);
    te::EditPlaybackContext::enableAudioWorkgroup(true); // D135: before any playback context exists
    // UI16: restore the saved appearance preference before any UI surface is built.
    style::setTheme(style::parseTheme(engine->getPropertyStorage().getPropertiesFile().getValue("appearanceTheme", "dark")));
    // D88: in place before any Edit exists. A marker left by the last launch has just quarantined the
    // plugin it names, so the session that was loading may be reopened (D97).
    quarantine = std::make_shared<PluginQuarantine>(engine->getPropertyStorage().getPropertiesFile(),
        engine->getPropertyStorage().getAppCacheFolder().getChildFile("PluginLoadGuard"));
    installed->quarantine = quarantine.get();
    clipboard = std::make_shared<AppClipboard>();
    quarantine->onFailure = [h = hooks](const PluginQuarantine::Entry& entry)
    { if (h->quarantined) h->quarantined(entry.name + " is quarantined: " + entry.reason.toLowerCase() + ". Its slots keep their settings."); };
    diagnostics = std::make_unique<AudioDiagnostics>(settingsDirectory.getChildFile("AudioDiagnostics.log")); // D135
    latency = std::make_unique<recordingLatency::Corrections>(*engine, settingsDirectory.getChildFile("RecordingLatency.json")); // D137
    latency->extraAdjustmentMs = [this] { return monitor != nullptr ? monitor->compensationSeconds() * 1000.0 : 0.0; };
}

EngineHost::~EngineHost() { monitor.reset(); latency.reset(); diagnostics.reset(); clipboard.reset(); }

AudioDiagnostics& EngineHost::audioDiagnostics() { return *diagnostics; }
recordingLatency::Corrections& EngineHost::recordingLatency() { return *latency; }

MonitorFx& EngineHost::monitorFx()
{
    if (monitor == nullptr)
    {
        monitor = std::make_unique<MonitorFx>(*engine, [this] { return hooks->masterOutputPair ? hooks->masterOutputPair() : -1; },
                                              [this] { return latency != nullptr ? latency->adjustmentMs() : 0.0; });
        monitor->forwardKey = [h = hooks](const juce::KeyPress& key) { return h->key && h->key(key); };
        monitor->onChanged = [h = hooks] { if (h->monitorChanged) h->monitorChanged(); };
    }
    return *monitor;
}
}
