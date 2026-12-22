#pragma once
#include "ProjectSession.h"
#include "StereoWidthPlugin.h"
#include "ChannelStrip.h"
#include "MainComponent.h"

namespace te = tracktion;

namespace composer
{
namespace
{
// Hosted audio-effect fixture: no instrument, no MIDI, so only audio-effect slots accept it.
class StripTestEffect : public juce::AudioPluginInstance
{
public:
    StripTestEffect() : AudioPluginInstance(BusesProperties()
        .withInput("Input", juce::AudioChannelSet::stereo(), true)
        .withOutput("Output", juce::AudioChannelSet::stereo(), true)) {}
    const juce::String getName() const override { return "D25 test effect"; }
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    using AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}
    void fillInPluginDescription(juce::PluginDescription& d) const override
    {
        d.name = "D25 test effect"; d.fileOrIdentifier = "/test/D25.vst3";
        d.uniqueId = 0xD25; d.deprecatedUid = 0xD25;
        d.pluginFormatName = "VST3"; d.isInstrument = false;
        d.numInputChannels = 2; d.numOutputChannels = 2;
    }
};
class StripTestEffectTwo final : public StripTestEffect
{
public:
    const juce::String getName() const override { return "D25 test effect two"; }
    void fillInPluginDescription(juce::PluginDescription& d) const override
    {
        StripTestEffect::fillInPluginDescription(d);
        d.name = "D25 test effect two"; d.fileOrIdentifier = "/test/D25b.vst3"; d.uniqueId = 0xD25B;
    }
};

// Resolve the real Tracktion track behind a session identity: other suites leave active edits
// behind, so the engine's first edit is not necessarily this document.
// Hosted instrument fixture: accepts MIDI, produces no audio, so it only fills the VI slot.
class StripTestInstrument : public juce::AudioPluginInstance
{
public:
    StripTestInstrument() : AudioPluginInstance(BusesProperties()
        .withInput("Input", juce::AudioChannelSet::stereo(), true)
        .withOutput("Output", juce::AudioChannelSet::stereo(), true)) {}
    const juce::String getName() const override { return "D25 test instrument"; }
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    using AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}
    void fillInPluginDescription(juce::PluginDescription& d) const override
    {
        d.name = "D25 test instrument"; d.fileOrIdentifier = "/test/D25inst.vst3";
        d.uniqueId = 0xD25A; d.deprecatedUid = 0xD25A;
        d.pluginFormatName = "VST3"; d.isInstrument = true;
        d.numInputChannels = 2; d.numOutputChannels = 2;
    }
};

te::AudioTrack* stripRawTrack(const juce::ValueTree& identity)
{
    for (auto* engine : te::Engine::getEngines())
        for (auto* edit : engine->getActiveEdits().getEdits())
            for (auto* track : te::getAudioTracks(*edit))
                if (track->state == identity) return track;
    return nullptr;
}

int stripChainIndex(te::AudioTrack& track, te::Plugin& plugin)
{
    for (int i = 0; i < track.pluginList.state.getNumChildren(); ++i)
        if (track.pluginList.state.getChild(i) == plugin.state) return i;
    return -1;
}

template <typename Type>
Type* stripChild(juce::Component& parent, const juce::String& title)
{
    for (auto* child : parent.getChildren())
        if (auto* typed = dynamic_cast<Type*>(child); typed != nullptr && typed->getTitle() == title)
            return typed;
    return nullptr;
}

void requireEveryStripControlIsNamed(juce::Component& parent)
{
    for (auto* child : parent.getChildren())
    {
        if (!child->isVisible()) continue;
        require(child->getTitle().isNotEmpty(), "Every visible channel-strip control keeps an accessible name");
        requireEveryStripControlIsNamed(*child);
    }
};
}

// D25 acceptance: channel primitives, the strip view of them, and the inspector command.
struct ChannelStripChecks
{
    static void run(const juce::File& directory, const juce::File& renders = {})
    {
    ProjectSession session(directory.getChildFile("ChannelStrip"));
    auto& engine = *te::Engine::getEngines()[0];
    engine.getPluginManager().createPluginInstance = [](const juce::PluginDescription& description, double, int, juce::String&)
        -> std::unique_ptr<juce::AudioPluginInstance>
    {
        if (description.name == "D25 test effect") return std::make_unique<StripTestEffect>();
        if (description.name == "D25 test effect two") return std::make_unique<StripTestEffectTwo>();
        if (description.name == "D25 test instrument") return std::make_unique<StripTestInstrument>();
        return {};
    };
    juce::PluginDescription firstEffect, secondEffect, instrumentDescription;
    StripTestEffect().fillInPluginDescription(firstEffect);
    StripTestEffectTwo().fillInPluginDescription(secondEffect);
    StripTestInstrument().fillInPluginDescription(instrumentDescription);

    // A hybrid channel accepts audio inserts before, after, or without its optional instrument.
    {
        const auto target = session.selectedTrackIdentity();
        require(session.loadEffect(firstEffect, target).wasOk(), "Hybrid insert does not require a virtual instrument");
        require(session.instrumentName(target) == "None" && session.effectNames(target).size() == 1,
            "Effect-only hybrid channel retains an empty instrument slot");
        require(session.undo() && session.effectNames(target).isEmpty() && session.redo()
            && session.effectNames(target).size() == 1, "Effect-only insert uses native undo/redo");
        require(session.play().wasOk(), "Play before loading plugins");
        require(session.loadEffect(secondEffect, target, 0).wasOk() && session.isPlaying()
            && session.effectNames(target)[0] == "D25 test effect two", "Insert order works without an instrument; playback continues");
        require(session.loadInstrument(instrumentDescription).wasOk() && session.effectNames(target).size() == 2 && session.isPlaying(),
            "Loading an instrument later preserves both inserts and keeps playing");
        session.stop();
        auto* channel = stripRawTrack(target);
        int instrumentIndex = -1, firstEffectIndex = -1;
        for (auto* plugin : channel->pluginList)
            if (auto* external = dynamic_cast<te::ExternalPlugin*>(plugin))
            {
                const int index = stripChainIndex(*channel, *plugin);
                if (static_cast<bool>(external->state["composerInstrument"])) instrumentIndex = index;
                else if (firstEffectIndex < 0) firstEffectIndex = index;
            }
        require(instrumentIndex >= 0 && firstEffectIndex > instrumentIndex, "The later instrument precedes existing audio inserts");
        require(session.removeInstrument().wasOk() && session.effectNames(target).size() == 2,
            "Removing the instrument preserves the insert block");
        const auto saved = directory.getChildFile("EffectOnlyHybrid.composer");
        require(session.save(saved).wasOk() && session.newComposition().wasOk() && session.open(saved).wasOk()
            && session.instrumentName() == "None" && session.effectNames(session.selectedTrackIdentity()).size() == 2,
            "Effect-only hybrid channel survives save/reopen");
        require(session.newComposition().wasOk(), "Reset the effect-only regression fixture");
    }

    const auto hybrid = session.trackIdentity(0);
    require(session.addBusTrack().wasOk(), "Create a bus channel for the strip checks");
    const auto bus = session.trackIdentity(1);

    // ---- Input trim: a real gain stage, before the inserts and the fader ------------------
    require(!session.hasInputTrimStage(hybrid) && std::abs(session.inputTrimDb(hybrid)) < 0.001,
        "A channel starts at unity trim with no extra stage");
    require(session.setInputTrimDb(hybrid, 30.0).failed() && session.setInputTrimDb(hybrid, -30.0).failed(),
        "Trim validates the -24 to +24 dB range");
    require(session.setInputTrimDb(bus, 6.0).wasOk() && session.hasInputTrimStage(bus)
        && std::abs(session.inputTrimDb(bus) - 6.0) < 0.01, "Trim creates one stage and reads back its value");
    require(session.undo() && !session.hasInputTrimStage(bus) && std::abs(session.inputTrimDb(bus)) < 0.001,
        "One undo removes the created trim stage and its value");
    require(session.redo() && std::abs(session.inputTrimDb(bus) - 6.0) < 0.01, "Redo restores the trim stage");

    // ---- Gesture: one undo step for a whole drag -----------------------------------------
    const auto beforeGesture = session.inputTrimDb(hybrid);
    session.beginChannelGesture("Input trim");
    require(session.setInputTrimDb(hybrid, -3.0).wasOk() && session.setInputTrimDb(hybrid, -6.0).wasOk()
        && session.setInputTrimDb(hybrid, -9.0).wasOk(), "Dragging a trim applies every intermediate value");
    session.endChannelGesture();
    require(std::abs(session.inputTrimDb(hybrid) + 9.0) < 0.01, "Trim ends at the dragged value");
    require(session.undo() && std::abs(session.inputTrimDb(hybrid) - beforeGesture) < 0.001,
        "A whole trim drag is a single undo step");

    // ---- Insert order: trim, then the serial effects, then the fader ---------------------
    require(session.loadEffect(firstEffect, bus).wasOk() && session.loadEffect(secondEffect, bus).wasOk(),
        "Load two external audio effects on the bus channel");
    auto* busTrack = stripRawTrack(bus);
    require(busTrack != nullptr, "The bus channel resolves to a real Tracktion track");
    require(session.effectNames(bus).size() == 2, "Both inserts are listed on the channel");
    const int fader = stripChainIndex(*busTrack, *busTrack->getVolumePlugin());
    int firstIndex = -1, secondIndex = -1, trimIndex = -1;
    for (auto* plugin : busTrack->pluginList)
    {
        if (plugin->getPluginType() == "composerInputTrim") trimIndex = stripChainIndex(*busTrack, *plugin);
        if (auto* external = dynamic_cast<te::ExternalPlugin*>(plugin))
        {
            if (external->getName() == "D25 test effect") firstIndex = stripChainIndex(*busTrack, *plugin);
            if (external->getName() == "D25 test effect two") secondIndex = stripChainIndex(*busTrack, *plugin);
        }
    }
    require(trimIndex >= 0 && firstIndex > trimIndex, "The trim stage sits before the insert effects");
    require(secondIndex > firstIndex && fader > secondIndex, "Serial inserts stay in order and before the fader");

    // ---- Bypass and ordering keep one-undo semantics -------------------------------------
    require(!session.effectBypassed(0, bus), "A freshly loaded insert is active");
    require(session.setEffectBypassed(0, bus, true).wasOk() && session.effectBypassed(0, bus),
        "Bypass is Tracktion plugin state");
    require(session.effectNames(bus).size() == 2, "Bypass does not remove the insert");
    require(session.undo() && !session.effectBypassed(0, bus), "Bypass undoes");
    require(session.moveEffect(0, bus, -1).failed() && session.moveEffect(1, bus, 1).failed(),
        "Ordering refuses to move an insert out of the block");
    require(session.moveEffect(0, bus, 1).wasOk() && session.effectNames(bus)[0] == "D25 test effect two",
        "Moving an insert later reorders the serial chain");
    require(session.undo() && session.effectNames(bus)[0] == "D25 test effect", "Reorder undoes");
    require(session.setEffectBypassed(5, bus, true).failed() && session.moveEffect(5, bus, 1).failed(),
        "A stale insert slot is rejected");

    // ---- Drag an insert to another slot or channel: move keeps the instance, Cmd copies ---------------------
    {
        const auto movedFrom = [&] { return stripRawTrack(bus); };
        te::Plugin* original = nullptr;
        for (auto* plugin : movedFrom()->pluginList)
            if (plugin->getName() == "D25 test effect") original = plugin;
        require(session.transferEffect(bus, 0, hybrid, -1, false).wasOk() && session.effectNames(bus).size() == 1
            && session.effectNames(hybrid).size() == 1 && session.effectNames(hybrid)[0] == "D25 test effect",
            "Dragging an insert onto another channel moves it");
        bool sameInstance = false;
        for (auto* plugin : stripRawTrack(hybrid)->pluginList) sameInstance = sameInstance || plugin == original;
        require(sameInstance, "A moved insert is the same plugin instance");
        require(session.undo() && session.effectNames(bus).size() == 2 && session.effectNames(hybrid).isEmpty()
            && session.effectNames(bus)[0] == "D25 test effect", "Moving an insert is one undo step");
        require(session.transferEffect(bus, 1, hybrid, -1, true).wasOk() && session.effectNames(bus).size() == 2
            && session.effectNames(hybrid).size() == 1 && session.effectNames(hybrid)[0] == "D25 test effect two",
            "Cmd-dragging an insert copies it");
        require(session.undo() && session.effectNames(hybrid).isEmpty(), "Copying an insert is one undo step");
        require(session.transferEffect(bus, 0, bus, -1, false).wasOk() && session.effectNames(bus)[0] == "D25 test effect two"
            && session.effectNames(bus)[1] == "D25 test effect", "Dragging an insert inside its channel reorders it");
        require(session.undo() && session.effectNames(bus)[0] == "D25 test effect", "Reordering by drag undoes");
        require(session.transferEffect(bus, 7, hybrid, -1, false).failed() && session.transferEffect(bus, 0, hybrid, 4, false).failed(),
            "A stale slot refuses the drag");
    }

    // ---- FX 1 can be bypassed like any other insert -------------------------------------
    require(session.setInstrumentBypassed(bus, true).failed(), "A channel without an instrument cannot be bypassed");
    require(session.setInstrumentBypassed(hybrid, true).failed(), "An empty FX 1 slot has nothing to bypass");
    require(session.selectTrack(0) && session.loadInstrument(instrumentDescription).wasOk(),
        "Load the instrument fixture into FX 1");
    require(session.instrumentName(hybrid) == "D25 test instrument" && !session.instrumentBypassed(hybrid),
        "A freshly loaded instrument plays");
    require(session.setInstrumentBypassed(hybrid, true).wasOk() && session.instrumentBypassed(hybrid),
        "The instrument can be bypassed");
    require(session.instrumentName(hybrid) == "D25 test instrument", "Bypass keeps the instrument loaded");
    require(session.undo() && !session.instrumentBypassed(hybrid), "Instrument bypass undoes");
    require(session.setInstrumentBypassed(hybrid, true).wasOk(), "Leave FX 1 bypassed for the strip check");

    // ---- Metering is a read of Tracktion's own channel meter -----------------------------
    const auto meter = session.trackMeter(bus);
    require(std::isfinite(meter.leftDb) && std::isfinite(meter.rightDb) && meter.leftDb <= 6.0,
        "The channel meter reports finite dB values");
    require(session.trackMeter({}).leftDb <= -100.0, "No channel selection means no meter reading");

    // ---- Trim and inserts survive save/reopen --------------------------------------------
    const auto file = directory.getChildFile("ChannelStrip.composer");
    require(session.save(file).wasOk() && session.open(file).wasOk(), "Save and reopen the strip document");
    const auto reopenedBus = session.trackIdentity(1);
    require(session.hasInputTrimStage(reopenedBus) && std::abs(session.inputTrimDb(reopenedBus) - 6.0) < 0.01,
        "Trim value and stage survive save/reopen");
    require(session.effectNames(reopenedBus).size() == 2 && !session.isModified(),
        "Inserts survive save/reopen with a clean document");

    // ---- The strip view follows the selected channel -------------------------------------
    MainComponent main(directory.getChildFile("ChannelStripUI"));
    main.setSize(1040, 740);
    // The strip window owns its own engine, so the hosted-effect fixture is installed there too.
    for (auto* instance : te::Engine::getEngines())
        instance->getPluginManager().createPluginInstance = engine.getPluginManager().createPluginInstance;
    require(main.session.addBusTrack().wasOk(), "Create a bus channel inside the strip window");
    const auto uiBus = main.session.trackIdentity(1);
    require(main.session.loadEffect(firstEffect, uiBus).wasOk() && main.session.loadEffect(secondEffect, uiBus).wasOk(),
        "Load two inserts on the bus channel inside the strip window");
    main.session.selectTrack(0);
    main.refresh();
    require(!main.strip.showsEmptyState() && main.strip.selectedChannelName() == "Piano",
        "The strip inspects the selected hybrid channel");
    auto titles = main.strip.sectionTitles();
    for (const auto* expected : { "Input", "Trim", "Inserts", "Sends", "Pan / Width", "Output" })
        require(titles.contains(expected), "The hybrid strip renders every channel section");
    require(!titles.contains("Plugin"), "The instrument lives in FX 1 instead of a separate plugin slot");
    require(!titles.contains("Fader"), "The fader keeps no title of its own");
    require(titles[titles.size() - 1] == "Output", "The output destination closes the strip");
    // Pan and width sit immediately before the untitled fader.
    require(titles.indexOf("Pan / Width") > titles.indexOf("Sends"), "Pan and width follow the inserts and sends");
    // A lone trim stage is centred on its column (D109: the left half of the strip).
    auto* trimForLayout = stripChild<juce::Slider>(main.strip, "Input trim");
    require(trimForLayout != nullptr
        && std::abs(trimForLayout->getBounds().getCentreX() - (main.strip.getWidth() - ChannelStrip::columnGapWidth) / 4) <= 12,
        "The trim knob is centred on its column");
    // The instrument slot is the first insert of a hybrid channel.
    require(stripChild<juce::TextButton>(main.strip, "FX 1: Choose instrument...") != nullptr,
        "FX 1 is offered as the instrument slot");
    {
        auto* emptyPower = stripChild<style::PowerButton>(main.strip, "FX 1 instrument power");
        require(emptyPower != nullptr && !emptyPower->isEnabled() && !emptyPower->getToggleState(),
            "The empty instrument slot shows a disabled power glyph");
    }
    require(main.session.loadInstrument(instrumentDescription).wasOk(), "Load the instrument in the strip window");
    main.refresh();
    {
        auto* instrumentSlot = stripChild<juce::TextButton>(main.strip, "FX 1: D25 test instrument");
        auto* instrumentPower = stripChild<style::PowerButton>(main.strip, "FX 1 instrument power");
        require(instrumentSlot != nullptr && instrumentPower != nullptr, "FX 1 shows the loaded instrument");
        require(instrumentPower->isEnabled() && instrumentPower->getToggleState()
            && instrumentSlot->getRight() <= instrumentPower->getX(),
            "The instrument row carries a live power glyph after the slot");
        main.toggleInstrumentBypass();
        require(main.session.instrumentBypassed(main.session.trackIdentity(0)), "The glyph bypasses the instrument");
        main.refresh();
        auto* bypassedPower = stripChild<style::PowerButton>(main.strip, "FX 1 instrument power");
        require(bypassedPower != nullptr && !bypassedPower->getToggleState(), "The bypassed instrument dims its glyph");
        main.toggleInstrumentBypass();
        require(!main.session.instrumentBypassed(main.session.trackIdentity(0)), "The glyph restores the instrument");
        main.refresh();
    }
    auto* nameField = stripChild<juce::Label>(main.strip, "Channel name");
    require(nameField != nullptr && nameField->getMinimumHorizontalScale() >= 1.0f,
        "A long channel name truncates with an ellipsis instead of shrinking");
    // Arm and monitor share the name line, with no descriptive caption of their own.
    auto* armOnNameLine = stripChild<style::TrackStateButton>(main.strip, "Arm");
    require(armOnNameLine != nullptr && nameField->getY() == armOnNameLine->getY(),
        "Record and monitor sit on the channel-name line");
    require(main.strip.controlCount() > 10, "The strip renders real controls, not only headings");
    requireEveryStripControlIsNamed(main.strip);

    main.session.selectTrack(1);
    main.refresh();
    require(main.strip.selectedChannelName() == "Bus 1" && main.strip.sectionTitles().contains("Inserts")
        && stripChild<juce::TextButton>(main.strip, "FX 2: D25 test effect") == nullptr,
        "A bus channel shows inserts and no instrument slot");
    require(main.strip.sectionTitles().contains("Sends"), "A bus channel keeps its sends section");

    // ---- The strip belongs to its own column, left of the sequencer ----------------------
    require(main.inspectorVisible && main.inspectorViewport.isVisible()
        && main.inspectorViewport.getViewedComponent() == &main.strip, "The inspector is a scrolling column");
    require(main.arrangement.getX() > main.inspectorViewport.getX() + main.inspectorViewport.getWidth() - 1,
        "The arrangement sits right of the strip, never over it");
    require(main.arrangement.getWidth() < main.getWidth() - 36, "The sequencer keeps the remaining width");
    require(main.strip.preferredHeight() > main.inspectorViewport.getHeight(),
        "At the minimum window size every strip section stays reachable by scrolling");

    // ---- Strip controls write the Tracktion channel --------------------------------------
    auto* faderSlider = stripChild<juce::Slider>(main.strip, "Fader");
    auto* panSlider = stripChild<juce::Slider>(main.strip, "Pan");
    auto* trimSlider = stripChild<juce::Slider>(main.strip, "Input trim");
    auto* muteButton = stripChild<juce::TextButton>(main.strip, "Mute");
    auto* soloButton = stripChild<juce::TextButton>(main.strip, "Solo");
    require(faderSlider && panSlider && trimSlider && muteButton && soloButton, "The strip exposes fader, pan, trim, mute and solo");
    require(trimSlider->getSliderStyle() == juce::Slider::RotaryHorizontalVerticalDrag
        && panSlider->getSliderStyle() == juce::Slider::RotaryHorizontalVerticalDrag,
        "Trim and pan are knobs, not a second vertical fader");
    require(faderSlider->getSliderStyle() == juce::Slider::LinearVertical && faderSlider->getHeight() >= 200,
        "The volume fader keeps the long throw");
    // Pointer-only controls: hover and active states carry the feedback, no focus rings.
    const std::function<bool(juce::Component&)> hasFocusedControl = [&](juce::Component& parent)
    {
        for (auto* child : parent.getChildren())
        {
            if (child->getWantsKeyboardFocus() || child->getMouseClickGrabsKeyboardFocus()) return true;
            if (hasFocusedControl(*child)) return true;
        }
        return false;
    };
    require(!hasFocusedControl(main.strip), "No channel-strip control takes keyboard focus");
    faderSlider->setValue(-6.5, juce::sendNotificationSync);
    panSlider->setValue(0.5, juce::sendNotificationSync);
    trimSlider->setValue(3.0, juce::sendNotificationSync);
    require(std::abs(main.session.trackGainDb(uiBus) + 6.5) < 0.05,
        "The fader writes the channel gain");
    require(std::abs(main.session.trackPan(uiBus) - 0.5) < 0.01, "The pan writes the channel pan");
    require(std::abs(main.session.inputTrimDb(uiBus) - 3.0) < 0.01, "The trim writes its stage");
    auto* widthKnob = stripChild<ChannelStrip::WidthKnob>(main.strip, "Stereo width");
    require(widthKnob != nullptr && widthKnob->getSliderStyle() == juce::Slider::RotaryHorizontalVerticalDrag
        && std::abs(widthKnob->getMaximum() - 2.0) < 1.0e-6,
        "Stereo width is its own knob next to pan, reading 0 to 200%");
    require(std::abs(main.session.trackWidth(uiBus) - 1.0) < 0.001, "A channel starts at normal 100% stereo width");
    widthKnob->setValue(0.0, juce::sendNotificationSync);
    require(std::abs(main.session.trackWidth(uiBus)) < 0.001 && main.session.hasWidthStage(uiBus),
        "Dragging the width knob to zero creates the mono stage");
    require(main.session.setTrackWidth(uiBus, 2.5).failed() && main.session.setTrackWidth(uiBus, -1.0).failed(),
        "Stereo width validates its 0 to 200% range");
    require(main.session.undo() && std::abs(main.session.trackWidth(uiBus) - 1.0) < 0.001,
        "One undo removes the width stage with its value");
    muteButton->setToggleState(true, juce::dontSendNotification);
    muteButton->onClick();
    require(main.session.trackMuted(uiBus), "Mute writes the Tracktion channel state");
    soloButton->setToggleState(true, juce::dontSendNotification);
    soloButton->onClick();
    require(main.session.trackSoloed(uiBus), "Solo writes the Tracktion channel state");

    // ---- Record arm is one shared state with the track header ---------------------------
    require(stripChild<style::TrackStateButton>(main.strip, "Arm") != nullptr
        && stripChild<style::TrackStateButton>(main.strip, "Monitor") != nullptr,
        "The strip uses the same record/monitor icons as the track header");
    main.session.selectTrack(0);
    main.refresh();
    auto* stripArm = stripChild<style::TrackStateButton>(main.strip, "Arm");
    require(stripArm != nullptr && !stripArm->getToggleState()
        && main.session.armedTrackIdentity() != main.session.trackIdentity(0), "The track starts unarmed");
    stripArm->onClick();
    require(main.session.armedTrackIdentity() == main.session.trackIdentity(0), "Strip Arm arms the recorded channel");
    main.refresh();
    stripArm = stripChild<style::TrackStateButton>(main.strip, "Arm");
    require(stripArm != nullptr && stripArm->getToggleState(), "Strip Arm lights up once armed");
    // The other direction: arming from the track header must show in the strip.
    const auto uiHybrid = main.session.trackIdentity(0);
    main.arrangement.onTrackCommand(command::trackArm, uiHybrid);
    require(main.session.armedTrackIdentity() == juce::ValueTree(), "The track header disarms the channel");
    main.refresh();
    stripArm = stripChild<style::TrackStateButton>(main.strip, "Arm");
    require(stripArm != nullptr && !stripArm->getToggleState(), "The strip follows a header disarm");
    main.arrangement.onTrackCommand(command::trackArm, uiHybrid);
    main.refresh();
    stripArm = stripChild<style::TrackStateButton>(main.strip, "Arm");
    require(main.session.armedTrackIdentity() == uiHybrid && stripArm != nullptr && stripArm->getToggleState(),
        "Arming from the track header lights the strip control");
    // D106 acceptance: the strip follows an audio track's input monitoring, from the strip and from elsewhere.
    {
        const auto selected = main.session.selectedTrackIndex();
        require(main.session.addAudioTrack().wasOk(), "Audio track for the monitor state");
        auto audio = main.session.selectedTrackIdentity();
        main.refresh();
        auto* stripMonitor = stripChild<style::TrackStateButton>(main.strip, "Monitor");
        require(stripMonitor != nullptr && !stripMonitor->getToggleState(), "Audio monitoring starts off in the strip");
        audio.setProperty("composerAudioMonitor", true, nullptr); // as an enable from the track header leaves it
        main.refresh();
        stripMonitor = stripChild<style::TrackStateButton>(main.strip, "Monitor");
        require(stripMonitor != nullptr && stripMonitor->getToggleState(), "The strip shows audio monitoring turned on elsewhere");
        stripMonitor->onClick();
        main.refresh();
        stripMonitor = stripChild<style::TrackStateButton>(main.strip, "Monitor");
        require(!main.session.audioMonitoring(audio) && stripMonitor != nullptr && !stripMonitor->getToggleState(),
            "Strip Monitor turns audio monitoring off and shows it");
        require(main.session.deleteTracks({ audio }).wasOk(), "Remove the audio track");
        main.session.selectTrack(selected);
        main.refresh();
    }

    // ---- Stereo width is a real mid/side stage, not a display value ---------------------
    require(main.session.setTrackWidth(uiBus, 0.75).wasOk() && main.session.hasWidthStage(uiBus),
        "Create the width stage for the signal checks");
    const auto widthTrack = stripRawTrack(uiBus);
    require(widthTrack != nullptr, "Resolve the bus track that carries the width stage");
    stereoWidth::StereoWidthPlugin* widthStage = nullptr;
    for (auto* plugin : widthTrack->pluginList)
        if (auto* typed = dynamic_cast<stereoWidth::StereoWidthPlugin*>(plugin)) widthStage = typed;
    require(widthStage != nullptr, "The width stage is a project-local Tracktion plugin");
    const auto renderWidth = [&](double width, float leftValue, float rightValue)
    {
        require(main.session.setTrackWidth(uiBus, width).wasOk(), "Set the width for the signal check");
        widthStage = nullptr;
        for (auto* plugin : widthTrack->pluginList)
            if (auto* typed = dynamic_cast<stereoWidth::StereoWidthPlugin*>(plugin)) widthStage = typed;
        require(widthStage != nullptr, "The width stage survives each value");
        widthStage->initialise({ te::TimePosition(), 48000.0, 512 });
        widthStage->reset();
        juce::AudioBuffer<float> buffer(2, 64);
        juce::FloatVectorOperations::fill(buffer.getWritePointer(0), leftValue, 64);
        juce::FloatVectorOperations::fill(buffer.getWritePointer(1), rightValue, 64);
        te::PluginRenderContext context(&buffer, 0, 64, nullptr, 0.0, te::TimeRange(), true, false, false, false);
        widthStage->applyToBuffer(context);
        return std::pair { buffer.getMagnitude(0, 0, 64), buffer.getMagnitude(1, 0, 64) };
    };
    const auto mono = renderWidth(0.0, 1.0f, -1.0f);
    require(mono.first < 1.0e-4f && mono.second < 1.0e-4f, "Width 0 removes the side signal");
    const auto normal = renderWidth(1.0, 1.0f, -1.0f);
    require(std::abs(normal.first - 1.0f) < 1.0e-3f && std::abs(normal.second - 1.0f) < 1.0e-3f,
        "Width 1 leaves the stereo pair unchanged");
    const auto half = renderWidth(0.5, 1.0f, -1.0f);
    require(std::abs(half.first - 0.5f) < 1.0e-3f && std::abs(half.second - 0.5f) < 1.0e-3f,
        "Half width halves the side signal");
    const auto wide = renderWidth(2.0, 1.0f, -1.0f);
    require(std::abs(wide.first - 2.0f) < 1.0e-3f && std::abs(wide.second - 2.0f) < 1.0e-3f,
        "Width 2 (200%) doubles the side signal");
    const auto centre = renderWidth(0.0, 0.5f, 0.5f);
    require(std::abs(centre.first - 0.5f) < 1.0e-3f && std::abs(centre.second - 0.5f) < 1.0e-3f,
        "Width leaves a centred signal untouched");
    require(main.session.setTrackWidth(uiBus, 1.0).wasOk(), "Return the channel to normal width");

    // ---- The width knob draws the widening it applies ----------------------------------
    main.session.selectTrack(1);
    const auto knobFace = [&](double width)
    {
        require(main.session.setTrackWidth(uiBus, width).wasOk(), "Set the width for the knob check");
        main.refresh();
        auto* knob = stripChild<ChannelStrip::WidthKnob>(main.strip, "Stereo width");
        require(knob != nullptr, "The width knob is present for the animation check");
        return knob->createComponentSnapshot(knob->getLocalBounds());
    };
    const auto closedFace = knobFace(0.0);
    const auto openedFace = knobFace(1.0);
    require(closedFace.isValid() && openedFace.isValid() && closedFace.getWidth() == openedFace.getWidth(),
        "The width knob renders at both ends of its range");
    {
        // The kit owns the fan's geometry; here it is enough that the face changes with the value.
        bool differs = false;
        for (int y = 0; y < closedFace.getHeight() && !differs; ++y)
            for (int x = 0; x < closedFace.getWidth() && !differs; ++x)
                differs = closedFace.getPixelAt(x, y) != openedFace.getPixelAt(x, y);
        require(differs,
            "The width knob redraws its widening graphic as the value changes");
    }

    // ---- Bypass and ordering stay reachable outside the strip too ------------------------
    main.session.selectTrack(1);
    main.refresh();
    require(main.strip.selectedChannelName() == "Bus 1", "The strip follows the bus selection");
    main.toggleEffectBypass(0);
    require(main.session.effectBypassed(0, uiBus), "Bypass is available without the popup menu");
    main.toggleEffectBypass(0);
    require(!main.session.effectBypassed(0, uiBus), "Bypass toggles back");
    main.moveEffect(0, 1);
    require(main.session.effectNames(uiBus)[0] == "D25 test effect two",
        "Ordering is available without the popup menu");
    main.session.undo();

    // ---- A range selection still inspects and edits only the active channel --------------
    main.setSize(1040, 740);
    require(main.session.selectTrack(0) && main.session.selectTrack(1, true)
        && main.session.selectedTrackIdentities().size() == 2, "Select a channel range");
    main.refresh();
    require(main.strip.selectedChannelName() == "Bus 1", "A range selection inspects the active channel only");
    auto* rangeFader = stripChild<juce::Slider>(main.strip, "Fader");
    const auto untouched = main.session.trackGainDb(main.session.trackIdentity(0));
    require(rangeFader != nullptr, "The strip keeps its fader during a range selection");
    rangeFader->setValue(-12.0, juce::sendNotificationSync);
    require(std::abs(main.session.trackGainDb(uiBus) + 12.0) < 0.05
        && std::abs(main.session.trackGainDb(main.session.trackIdentity(0)) - untouched) < 0.01,
        "The strip never edits every channel in a range selection");
    main.session.clearTrackSelection();

    // ---- Sends expose a level knob and an explicit pre/post choice ----------------------
    // Row controls are rebuilt whenever the model changes, so every lookup happens after the
    // last refresh: a held pointer would dangle.
    const auto sendRow = [&main]()
    {
        return std::make_tuple(
            stripChild<style::TapButton>(main.strip, "Send to FX 1 placement"),
            stripChild<juce::TextButton>(main.strip, "FX 1"),
            stripChild<juce::Slider>(main.strip, "Send level to FX 1"),
            stripChild<juce::Label>(main.strip, "Send level to FX 1 in dB"),
            stripChild<style::PowerButton>(main.strip, "Send to FX 1 power"));
    };
    main.session.selectTrack(0);
    require(main.session.addFxTrack().wasOk(), "Create an FX return for the send checks");
    main.session.selectTrack(0);
    main.refresh();
    {
        // As on a mixer strip: no row per unused return; an empty send shows its disabled upper row and a "+".
        require(stripChild<juce::TextButton>(main.strip, "Send to FX 1") == nullptr, "An unused return gets no row of its own");
        auto* emptyTap = stripChild<style::TapButton>(main.strip, "Empty send placement");
        auto* emptyKnob = stripChild<juce::Slider>(main.strip, "Empty send level");
        auto* plus = stripChild<juce::TextButton>(main.strip, "New send...");
        require(emptyTap != nullptr && !emptyTap->isEnabled() && emptyKnob != nullptr && !emptyKnob->isEnabled()
            && plus != nullptr && plus->getButtonText() == "+" && emptyKnob->getBottom() <= plus->getY(),
            "The empty send previews placement and level, disabled, above its \"+\"");
    }
    const auto returns = main.session.fxBuses();
    const auto fx = std::find_if(returns.begin(), returns.end(), [](const auto& r) { return r.name == "FX 1"; });
    require(fx != returns.end(), "The FX return is offered as a send destination");
    require(main.session.setSend(main.session.trackIdentity(0), fx->bus, true, 0.0, false).wasOk(),
        "Create the send as the sends menu does");
    require(main.session.sends(main.session.trackIdentity(0)).size() == 1,
        "The send is created and active");
    main.refresh();
    {
        auto [placement, sendSlot, sendKnob, sendReadout, sendPower] = sendRow();
        require(sendKnob != nullptr && placement != nullptr && sendSlot != nullptr
            && sendReadout != nullptr && sendPower != nullptr, "A send row carries its own controls");
        require(sendKnob->getSliderStyle() == juce::Slider::RotaryHorizontalVerticalDrag
            && !placement->getToggleState(), "The send starts post-fader with a knob, not a menu-only level");
        require(sendReadout->getText().contains("dB"), "A send carries its own dB readout");
        require(placement->getRight() <= sendKnob->getX() && sendKnob->getRight() <= sendReadout->getX()
            && sendKnob->getBottom() <= sendSlot->getY() && sendSlot->getRight() <= sendPower->getX(),
            "A send reads placement, level knob and dB above its slot and power");
        require(sendPower->getToggleState() && main.session.sends(main.session.trackIdentity(0)).front().enabled,
            "A new send starts powered on");
        sendPower->onClick();
    }
    require(!main.session.sends(main.session.trackIdentity(0)).front().enabled,
        "The send power glyph bypasses the send");
    main.refresh();
    {
        auto [placement, sendSlot, sendKnob, sendReadout, sendPower] = sendRow();
        juce::ignoreUnused(placement, sendSlot, sendKnob, sendReadout);
        require(sendPower != nullptr && !sendPower->getToggleState(), "The bypassed send shows a dimmed glyph");
        sendPower->onClick();
    }
    require(main.session.sends(main.session.trackIdentity(0)).front().enabled, "Powering the send back on restores it");
    main.refresh();
    {
        auto [placement, sendSlot, sendKnob, sendReadout, sendPower] = sendRow();
        juce::ignoreUnused(sendSlot, sendPower);
        require(sendKnob != nullptr && sendReadout != nullptr, "The send row survives the power cycle");
        sendKnob->setValue(-9.0, juce::sendNotificationSync);
        require(std::abs(main.session.sends(main.session.trackIdentity(0)).front().levelDb + 9.0) < 0.05,
            "The send knob writes the aux send level");
        require(sendReadout->getText().startsWith("-9.0"), "The send dB readout follows the knob");
        require(placement != nullptr, "The send still offers its placement control");
        placement->onClick();
    }
    require(main.session.sends(main.session.trackIdentity(0)).front().preFader, "The send switched to pre-fader");
    main.refresh();
    {
        auto [placement, sendSlot, sendKnob, sendReadout, sendPower] = sendRow();
        juce::ignoreUnused(sendSlot, sendKnob, sendReadout, sendPower);
        require(placement != nullptr && placement->getToggleState(),
            "The send row shows its pre/post placement");
    }
    // D93: buses own aux returns too, so FX 1's aux number is looked up, never assumed.
    int fxOneBus = -1;
    for (const auto& entry : main.session.fxBuses()) if (entry.name == "FX 1") fxOneBus = entry.bus;
    require(main.session.setSend(main.session.trackIdentity(0), fxOneBus, true, -6.0, true).wasOk(), "Keep one send for the layout check");
    main.refresh();
    require(stripChild<juce::Slider>(main.strip, "Send level to FX 1") != nullptr,
        "Sends are listed one under the other like the insert effects");

    // ---- Choosing the effect sets up the whole send -------------------------------------
    require(main.createSendWithEffect(firstEffect), "Choosing an effect creates the return, the insert and the send");
    require(main.session.sends(main.session.trackIdentity(0)).size() == 2,
        "The one-step send is added next to the existing one");
    require(main.session.selectedTrackIdentity() == main.session.trackIdentity(0),
        "The source channel stays selected after the one-step send");
    bool hostsEffect = false;
    for (int i = 0; i < main.session.trackNames().size(); ++i)
    {
        const auto track = main.session.trackIdentity(i);
        if (main.session.role(track) == ProjectSession::TrackRole::fx && main.session.effectNames(track).size() == 1)
            hostsEffect = true;
    }
    require(hostsEffect, "The chosen effect is loaded on the new FX return");
    main.refresh();
    require(stripChild<juce::Slider>(main.strip, "Send level to FX 2") != nullptr,
        "The new send appears with its own level knob");

    // ---- A new insert can land between two existing effects ------------------------------
    main.session.selectTrack(1);
    main.session.loadEffect(firstEffect, uiBus);
    require(main.session.loadEffect(secondEffect, uiBus, 0).wasOk(), "Insert an effect before the first slot");
    require(main.session.effectNames(uiBus)[0] == "D25 test effect two"
        && main.session.effectNames(uiBus)[1] == "D25 test effect",
        "Inserting before a slot lands between the existing inserts");
    require(main.session.undo() && main.session.effectNames(uiBus)[0] == "D25 test effect",
        "An inserted insert undoes as one step");
    // Back to the two inserts the earlier checks left in place for the rendered evidence.
    require(main.session.undo() && main.session.effectNames(uiBus).size() == 2,
        "Undoing the extra insert restores the channel chain");

    // ---- D109: the second column shows what the selected channel feeds -------------------
    {
        auto& session = main.session;
        const auto source = session.trackIdentity(0);
        session.selectTrack(0);
        main.refresh();
        const auto master = session.masterTrackIdentity();
        require(main.secondStrip.channel() == master && main.secondStrip.getX() > 0
            && main.secondStrip.getRight() <= main.strip.getWidth()
            && main.inspectorViewport.getWidth() == style::metrics::inspectorWidth,
            "D109 a track without a bus shows the master, inside the drawer's width");
        require(!main.secondStrip.sectionTitles().contains("Track")
            && stripChild<style::TrackStateButton>(main.secondStrip, "Arm")->isVisible() == false,
            "D109 the second column has no track details");
        const auto top = [](ChannelStrip& strip, const char* title)
        { return strip.getY() + stripChild<juce::Component>(strip, title)->getY(); };
        require(top(main.strip, "Mute") == top(main.secondStrip, "Mute")
            && top(main.strip, "Fader") == top(main.secondStrip, "Fader")
            && top(main.strip, "Output destination") == top(main.secondStrip, "Output destination"),
            "D109 faders, mute and output line up");
        {
            // In a tall window the columns take two thirds of the drawer, through the fader.
            const auto size = main.getBounds();
            const auto height = [&] { return stripChild<juce::Slider>(main.strip, "Fader")->getHeight(); };
            main.setSize(size.getWidth(), 1400);
            const int first = height();
            main.setSize(size.getWidth(), 1700);
            require(first > 208 && std::abs(height() - first - 200) <= 1
                && stripChild<juce::Slider>(main.secondStrip, "Fader")->getHeight() == height()
                && top(main.strip, "Fader") == top(main.secondStrip, "Fader")
                && main.strip.getHeight() - stripChild<juce::Component>(main.strip, "Output destination")->getBottom() < 60,
                "D109 the columns take two thirds of a tall drawer and stay on its bottom edge");
            main.setBounds(size);
        }
        require(session.setTrackOutput(source, uiBus).wasOk(), "D109 route to the bus");
        main.refresh();
        require(main.secondStrip.channel() == uiBus, "D109 the second column follows the output");
        require(session.undo(), "D109 undo the route");
        main.refresh();
        require(main.secondStrip.channel() == master, "D109 undo returns to the master");
        require(session.setTrackOutput(source, uiBus).wasOk(), "D109 route to the bus again");
        main.refresh();
        stripChild<juce::Slider>(main.secondStrip, "Fader")->setValue(-4.0, juce::sendNotificationSync);
        require(std::abs(session.trackGainDb(uiBus) + 4.0) < 0.05 && session.selectedTrackIdentity() == source,
            "D109 editing the second column never moves the selection");
        main.toggleEffectBypass(0, uiBus);
        require(session.effectBypassed(0, uiBus) && session.selectedTrackIdentity() == source, "D109 its inserts act on it");
        main.toggleEffectBypass(0, uiBus);

        auto* slot = stripChild<juce::TextButton>(main.strip, "FX 1");
        require(slot != nullptr, "D109 the send keeps its slot");
        slot->onClick();
        main.refresh();
        require(session.role(main.secondStrip.channel()) == ProjectSession::TrackRole::fx
            && main.strip.destinationMark() == stripChild<juce::TextButton>(main.strip, "FX 1"),
            "D109 a click on a send shows its channel and marks it");
        stripChild<juce::TextButton>(main.strip, "Output destination")->onClick();
        main.refresh();
        require(main.secondStrip.channel() == uiBus
            && main.strip.destinationMark() == stripChild<juce::TextButton>(main.strip, "Output destination"),
            "D109 Output returns to the output");
        require(main.commands.find(command::nextStripDestination) != nullptr
            && main.commands.invoke(command::nextStripDestination)
            && session.role(main.secondStrip.channel()) == ProjectSession::TrackRole::fx,
            "D109 the command steps to the first send");
        require(main.commands.invoke(command::nextStripDestination) && main.commands.invoke(command::nextStripDestination)
            && main.secondStrip.channel() == uiBus, "D109 the command cycles back to the output");
        const auto selectionBefore = session.selectedTrackIdentities();
        require(main.createSendWithEffect(firstEffect, uiBus) && session.selectedTrackIdentities() == selectionBefore
            && session.sends(uiBus).size() == 1, "D109 a new send from the second column keeps the selection");
        require(session.undo() && session.undo() && session.undo(), "D109 undo the bus send");
        main.refresh();

        for (int i = 0; i < session.trackNames().size(); ++i)
            if (session.trackIdentity(i) == master) session.selectTrack(i);
        main.refresh();
        require(!main.secondStrip.channel().isValid() && main.secondStrip.controlCount() == 0
            && main.inspectorViewport.getWidth() == style::metrics::inspectorWidth,
            "D109 the master leaves the second column empty");
        require(session.resetTrackOutput(source).wasOk(), "D109 restore the route");
        session.selectTrack(1);
        main.refresh();
    }

    // ---- The inspector visibility command uses the shared registry -----------------------
    require(main.commands.find(command::trackInspector) != nullptr, "The inspector command is registered");
    require(!main.commands.search("Toggle channel strip inspector").empty(), "The inspector command is searchable");
    require(main.commands.shortcut(command::trackInspector).isNotEmpty(), "The inspector command has a live default binding");
    const auto binding = juce::KeyPress('Y', juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier, 0);
    main.commands.manager.getKeyMappings()->clearAllKeyPresses(command::trackInspector);
    main.commands.manager.getKeyMappings()->addKeyPress(command::trackInspector, binding);
    main.updateCommandHints();
    const auto widthWithStrip = main.arrangement.getWidth();
    require(main.commands.dispatch(binding) && !main.inspectorVisible && !main.inspectorViewport.isVisible(),
        "The remapped binding hides the inspector");
    require(main.arrangement.getWidth() > widthWithStrip, "Hiding the inspector returns the width to the sequencer");
    require(main.commands.dispatch(binding) && main.inspectorVisible, "The same binding shows the inspector again");

    if (renders != juce::File())
    {
        require(renders.createDirectory().wasOk(), "Create the render directory");
        // Lamps for the rendered evidence: solo on the bus, mute on the hybrid channel.
        main.session.setTrackState({ uiBus }, true, true);
        main.session.setTrackState({ main.session.trackIdentity(0) }, false, true);
        for (const auto size : { juce::Point<int>(1040, 740), juce::Point<int>(1440, 900) })
        {
            main.setSize(size.x, size.y);
            main.session.selectTrack(1);
            main.refresh();
            juce::MemoryOutputStream stream;
            require(juce::PNGImageFormat().writeImageToStream(main.createComponentSnapshot(main.getLocalBounds()), stream)
                && renders.getChildFile("d25-inspector-" + juce::String(size.x) + "x" + juce::String(size.y) + ".png")
                       .replaceWithData(stream.getData(), stream.getDataSize()),
                "Render the channel-strip inspector");
            main.session.selectTrack(0);
            main.refresh();
            juce::MemoryOutputStream hybridStream;
            require(juce::PNGImageFormat().writeImageToStream(main.createComponentSnapshot(main.getLocalBounds()), hybridStream)
                && renders.getChildFile("d25-inspector-hybrid-" + juce::String(size.x) + ".png")
                       .replaceWithData(hybridStream.getData(), hybridStream.getDataSize()),
                "Render the hybrid channel strip");
        }
    }

    // ---- No selected channel has an explicit empty state --------------------------------
    // D29: the master always survives, so deleting every channel empties the musical document and
    // keeps one selectable output stage. The explicit empty state now needs no selected channel.
    std::vector<juce::ValueTree> everything;
    for (int i = 0; i < main.session.trackNames().size(); ++i)
        if (main.session.role(main.session.trackIdentity(i)) != ProjectSession::TrackRole::master)
            everything.push_back(main.session.trackIdentity(i));
    require(!everything.empty() && main.session.deleteTracks(everything, true).wasOk(), "Delete every channel");
    main.refresh();
    require(main.session.musicalTrackCount() == 0 && main.session.hasMasterTrack(),
        "The master survives a full channel deletion");
    main.session.clearTrackSelection();
    main.refresh();
    require(main.strip.showsEmptyState() && main.strip.sectionTitles().isEmpty() && main.strip.controlCount() == 0,
        "Without a selected channel the strip shows an explicit empty state");
    }
};
}
