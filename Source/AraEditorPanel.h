#pragma once
#include "ComposerTheme.h"
#include "InterfaceScale.h"
#include "ProjectSession.h"

namespace composer
{
// D87: shown over the window while Render ARA to Audio runs (the render blocks, running the message loop): the
// workspace dimmed, and a `panel` box with what is being rendered and the kit's indeterminate sweep bar.
struct AraRenderOverlay final : juce::Component, private juce::Timer
{
    explicit AraRenderOverlay(juce::StringArray partNames) : names(std::move(partNames))
    {
        setTitle("Rendering ARA to audio");
        setInterceptsMouseClicks(true, true);
        startTimerHz(60);
    }
    juce::Rectangle<int> box() const { return getLocalBounds().withSizeKeepingCentre(std::min(440, getWidth() - 24), 16 + 24 + 6 + 18 + 12 + 4 + 16); }
    void paint(juce::Graphics& g) override
    {
        g.fillAll(palette::background.withAlpha(0.72f));
        const auto frame = box();
        g.setColour(palette::surface);
        g.fillRect(frame);
        g.setColour(palette::divider);
        g.drawRect(frame, 1);
        auto area = frame.reduced(16);
        g.setColour(palette::text);
        g.setFont(style::font(style::metrics::heading).boldened());
        g.drawText(juce::String::fromUTF8("Rendering ARA to audio\xe2\x80\xa6"), area.removeFromTop(24), juce::Justification::centredLeft, true);
        area.removeFromTop(6);
        g.setColour(palette::secondary);
        g.setFont(style::font(13.0f));
        g.drawText(names.joinIntoString(", "), area.removeFromTop(18), juce::Justification::centredLeft, true);
        area.removeFromTop(12);
        bar = area.removeFromTop(4).toFloat();
        style::paintSweepBar(g, bar, std::fmod((juce::Time::getMillisecondCounterHiRes() - started) / 1000.0, style::sweepSeconds) / style::sweepSeconds);
    }
    void timerCallback() override { if (!bar.isEmpty()) repaint(bar.getSmallestIntegerContainer()); }
    juce::StringArray names;
    juce::Rectangle<float> bar;
    const double started = juce::Time::getMillisecondCounterHiRes();
};

// D87: the bottom editor panel's content for an ARA part (boards 2 and 3 of the D87 mockup). A 28-px header with
// the track colour, the plugin's name, the track and the selected ARA parts, and the kit's detach button; below
// it the plugin's own editor, which is never restyled. The embedded editor is the component Tracktion creates as
// that plugin's window (ProjectSession::embeddedPluginEditor), so the engine closes it whenever the part's ARA
// instance goes: delete, undo, leaving ARA, another document. Detached, the editor lives in the floating plugin
// window (F03); closing that window re-attaches it. A part whose plugin is unavailable shows a notice instead.
class AraEditorPanel final : public juce::Component, private juce::Timer
{
public:
    static constexpr int headerHeight = 28, defaultBodyHeight = 240;

    explicit AraEditorPanel(ProjectSession& owner) : session(owner)
    {
        setTitle("ARA editor");
        addChildComponent(removeButton);
        removeButton.setColour(juce::TextButton::textColourOffId, palette::danger);
        removeButton.onClick = [this] { if (onRemoveAra) onRemoveAra(); };
    }
    ~AraEditorPanel() override { release(); }

    std::function<void()> onRemoveAra, onMinimumChanged;
    // D123 feedback: the editor opens in its own window; docked it fills the lower panel. The header's button
    // sends the docked editor to its own window; closing that window closes the editor.
    std::function<void()> onFloatingClosed;
    std::function<juce::String()> removeShortcut;

    // The ARA part the arrangement asks for: in its own window (`floating`) or in this panel, which the owner
    // shows only for a docked editor with a valid part.
    void show(const juce::ValueTree& part, bool floating)
    {
        shownPart = part;
        const auto view = session.audioPart(part);
        if (!view || view->araPlugin.isEmpty()) { release(); return; }
        pluginName = view->araPlugin;
        problem = view->araProblem;
        auto* plugin = problem.isEmpty() ? session.araEditorPlugin(part) : nullptr;
        if (problem.isEmpty() && plugin == nullptr) problem = "could not be opened";
        describe(part);
        if (plugin == nullptr) { release(); layoutNotice(); return; }
        // One editor per ARA plugin: the instance already showing keeps the editor while its part is live.
        auto* current = dynamic_cast<tracktion::ExternalPlugin*>(host.get());
        const bool keep = current != nullptr && current->desc.createIdentifierString() == plugin->desc.createIdentifierString()
                       && session.araEditorPlugin(hostPart) == current;
        if (!keep)
        {
            release();
            host = plugin;
            hostPart = part;
        }
        if (detached != floating)
        {
            if (showing()) plugin->windowState->closeWindowExplicitly();
            detached = floating;
        }
        if (!showing()) open();
        if (detached) startTimerHz(4); else stopTimer();
        describe(part);
        session.showAraSelection(part);
        layoutNotice();
        repaint();
    }
    // Closes the editor, embedded or floating, and forgets the instance.
    void release()
    {
        stopTimer();
        if (auto* plugin = host.get(); plugin != nullptr && plugin->windowState != nullptr) plugin->windowState->closeWindowExplicitly();
        host = nullptr;
        hostPart = {};
        detached = false;
        setBodyMinimum(defaultBodyHeight);
    }
    void setDetached(bool shouldDetach)
    {
        auto* plugin = host.get();
        if (plugin == nullptr || plugin->windowState == nullptr || detached == shouldDetach) return;
        plugin->windowState->closeWindowExplicitly();
        detached = shouldDetach;
        open();
        if (detached) startTimerHz(4); else stopTimer();
        describe(shownPart); // the button shows which way it goes now
        repaint();
    }
    bool isDetached() const { return detached; }
    // An overlay of the window (a question, Commands search) is showing: the plugin's native view, which would
    // sit above every JUCE component, hides until it has gone.
    void setCovered(bool shouldCover)
    {
        covered = shouldCover;
        if (auto* holder = embedded.getComponent(); holder != nullptr && holder->editor != nullptr) holder->editor->setVisible(!covered);
    }
    bool unavailable() const { return problem.isNotEmpty(); }
    juce::String heading() const { return pluginName + " " + problem; }
    juce::Component* embeddedEditor() const { return embedded.getComponent(); }
    int minimumHeight() const { return headerHeight + bodyMinimum; }

    // ProjectSession::embeddedPluginEditor: the plugin's window while its editor is attached here.
    std::unique_ptr<juce::Component> createEmbedded(tracktion::Plugin& plugin)
    {
        auto* external = dynamic_cast<tracktion::ExternalPlugin*>(&plugin);
        if (external == nullptr || external != host.get() || detached) return {};
        auto* instance = external->getAudioPluginInstance();
        auto* editor = instance != nullptr ? instance->createEditorAndMakeActive() : nullptr;
        if (editor == nullptr) return {};
        auto holder = std::make_unique<Embedded>(*this, editor);
        addAndMakeVisible(*holder);
        embedded = holder.get();
        setCovered(covered);
        resized();
        return holder;
    }

    void paint(juce::Graphics& g) override
    {
        auto area = getLocalBounds();
        auto header = area.removeFromTop(headerHeight);
        g.setColour(palette::surface);
        g.fillRect(header);
        g.setColour(trackColour);
        g.fillRect(header.removeFromLeft(4));
        header.removeFromLeft(10);
        if (unavailable())
        {
            style::drawIcon(g, style::Icon::warning, header.removeFromLeft(14).toFloat().withSizeKeepingCentre(14, 14), palette::danger);
            header.removeFromLeft(8);
        }
        const auto nameFont = style::font(13.0f).boldened();
        g.setFont(nameFont);
        g.setColour(unavailable() ? palette::danger : palette::text);
        const int nameWidth = juce::roundToInt(juce::GlyphArrangement::getStringWidth(nameFont, pluginName)) + 2;
        g.drawText(pluginName, header.removeFromLeft(nameWidth), juce::Justification::centredLeft, false);
        header.removeFromLeft(10);
        header.removeFromRight(rightInset);
        g.setFont(style::font(11.0f));
        g.setColour(palette::secondary);
        g.drawText(context, header, juce::Justification::centredLeft, true);

        g.setColour(palette::canvas);
        g.fillRect(area);
        if (unavailable())
        {
            auto box = noticeBounds();
            auto top = box.removeFromTop(20);
            style::drawIcon(g, style::Icon::warning, top.removeFromLeft(16).toFloat().withSizeKeepingCentre(16, 16), palette::danger);
            top.removeFromLeft(8);
            g.setFont(style::font(style::metrics::heading).boldened());
            g.setColour(palette::text);
            g.drawText(heading(), top, juce::Justification::centredLeft, true);
            box.removeFromTop(10);
            g.setFont(style::font(13.0f));
            g.setColour(palette::secondary);
            g.drawFittedText(problem == "is quarantined"
                    ? "The part plays its original audio. Its ARA edits stay in the project and come back when the plugin is released from quarantine."
                    : "The part plays its original audio. Its ARA edits stay in the project and come back when the plugin is available on this computer.",
                box.removeFromTop(36), juce::Justification::topLeft, 2, 1.0f);
        }
        else if (detached)
        {
            g.setFont(style::font(13.0f));
            g.setColour(palette::secondary);
            g.drawText(pluginName + " is open in its own window.", area, juce::Justification::centred, true);
        }
    }
    void resized() override
    {
        // The header leaves the panel's close button its place at the right end.
        if (auto* editor = embedded.getComponent()) editor->place(getLocalBounds().withTrimmedTop(headerHeight));
        layoutNotice();
    }

private:
    friend struct AraUIChecks;
    friend struct InterfaceScaleChecks; // D145
    static constexpr int rightInset = 36;

    // The plugin's editor inside the panel. Tracktion owns it as the plugin's window.
    // D145: the holder undoes the interface scale, so the editor keeps its own size inside a scaled window.
    struct Embedded final : juce::Component, interfaceScale::Dependent
    {
        Embedded(AraEditorPanel& p, juce::AudioProcessorEditor* e) : panel(&p), editor(e) { addAndMakeVisible(*editor); }
        ~Embedded() override { editor.reset(); }
        void resized() override
        {
            if (editor == nullptr || fitting) return;
            const juce::ScopedValueSetter<bool> scope(fitting, true);
            // A resizable editor fills the panel; the plugin answers with the size it accepts.
            if (editor->isResizable()) editor->setBounds(getLocalBounds());
            else editor->setTopLeftPosition(std::max(0, (getWidth() - editor->getWidth()) / 2), 0);
            report();
        }
        void childBoundsChanged(juce::Component*) override { if (!fitting) report(); }
        void report()
        {
            if (panel == nullptr || editor == nullptr) return;
            // Taller than the panel: the plugin's minimum, which the panel grows to.
            if (!editor->isResizable() || editor->getHeight() > getHeight()) panel->setBodyMinimum(juce::roundToInt(std::ceil(static_cast<float>(editor->getHeight()) / scale())));
        }
        static float scale() { return juce::Desktop::getInstance().getGlobalScaleFactor(); }
        void place(juce::Rectangle<int> area)
        {
            setTransform(juce::AffineTransform::scale(1.0f / scale()));
            setBounds((area.toFloat() * scale()).toNearestInt());
        }
        void interfaceScaleChanged() override { if (panel != nullptr) panel->resized(); report(); }
        juce::Component::SafePointer<AraEditorPanel> panel;
        std::unique_ptr<juce::AudioProcessorEditor> editor;
        bool fitting = false;
    };

    bool showing() const
    {
        auto* plugin = host.get();
        return plugin != nullptr && plugin->windowState != nullptr && plugin->windowState->isWindowShowing()
            && (detached || embedded != nullptr);
    }
    void open()
    {
        if (auto* plugin = host.get(); plugin != nullptr) plugin->showWindowExplicitly();
    }
    void describe(const juce::ValueTree& part)
    {
        // "Lead vocal · Verse take 3.wav, Chorus take 1.wav": the track of the part, then the selected ARA parts.
        juce::StringArray names;
        int track = -1;
        const auto selection = session.selectedArrangementParts();
        for (const auto& info : session.parts())
        {
            if (info.identity == part) track = info.track;
            const bool selected = std::find(selection.begin(), selection.end(), info.identity) != selection.end();
            if (info.identity == part || (selected && session.isAraPart(info.identity))) names.add(info.name);
        }
        const auto identity = track >= 0 ? session.trackIdentity(track) : juce::ValueTree();
        trackColour = identity.isValid() ? session.trackColour(identity) : palette::accent;
        context = (identity.isValid() ? session.trackName(identity) + juce::String::fromUTF8(" \xc2\xb7 ") : juce::String()) + names.joinIntoString(", ");
        removeButton.setVisible(unavailable());
        removeButton.setTooltip(withShortcut("Remove ARA", removeShortcut ? removeShortcut() : juce::String()));
    }
    juce::Rectangle<int> noticeBounds() const
    {
        const auto body = getLocalBounds().withTrimmedTop(headerHeight);
        return body.withSizeKeepingCentre(std::min(520, body.getWidth() - 32), 104);
    }
    void layoutNotice()
    {
        const auto box = noticeBounds();
        removeButton.setBounds(box.getRight() - 104, box.getBottom() - style::metrics::controlHeight, 104, style::metrics::controlHeight);
    }
    void setBodyMinimum(int height)
    {
        height = std::max(120, height);
        if (height == bodyMinimum) return;
        bodyMinimum = height;
        juce::Component::SafePointer<AraEditorPanel> safe(this);
        juce::MessageManager::callAsync([safe] { if (safe != nullptr && safe->onMinimumChanged) safe->onMinimumChanged(); });
    }
    void timerCallback() override
    {
        // The floating window was closed: the editor is closed.
        if (detached && !showing())
        {
            release();
            repaint();
            if (onFloatingClosed) onFloatingClosed();
        }
    }

    ProjectSession& session;
    tracktion::SafeSelectable<tracktion::Plugin> host;
    juce::ValueTree hostPart, shownPart;
    juce::Component::SafePointer<Embedded> embedded;
    juce::TextButton removeButton { "Remove ARA" };
    juce::String pluginName, problem, context;
    juce::Colour trackColour = palette::accent;
    int bodyMinimum = defaultBodyHeight;
    bool detached = false, covered = false;
};
}
