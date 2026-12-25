#include "ComposerStyleMotion.h"
#include <algorithm>
#include <cmath>
#include <map>

namespace composer::style::motion
{
namespace
{
bool& switchedOn() { static bool on = true; return on; }
const std::function<float(float)>& outCurve() { static const auto f = juce::Easings::createCubicBezier(0.2f, 0.0f, 0.0f, 1.0f); return f; }
const std::function<float(float)>& inCurve() { static const auto f = juce::Easings::createCubicBezier(0.4f, 0.0f, 1.0f, 1.0f); return f; }
}

#if ! JUCE_MAC
bool reduceMotion() { return false; }
#endif

float easeOut(float p) { return outCurve()(juce::jlimit(0.0f, 1.0f, p)); }
float easeIn(float p) { return inCurve()(juce::jlimit(0.0f, 1.0f, p)); }
void setEnabled(bool on) { switchedOn() = on; }
bool enabled() { return switchedOn(); }
int duration(int ms, Kind kind)
{
    if (!enabled()) return 0;
    if (kind == Kind::move && reduceMotion()) return 0;
    return ms;
}

// Frames are stepped to the time they run, not to the vertical blank's timestamp: while the message
// thread is busy (a view switch takes its pictures) macOS keeps the oldest vertical blank, and a
// transition started then would take that stale time as its start and lose its first frames.
Tween::Tween(juce::Component& h, std::function<void()> onFrame, float initial)
    : host(h), frame(std::move(onFrame)), current(initial), goal(initial),
      vblank(&h, [this] { updateAt(juce::Time::getMillisecondCounterHiRes()); }) {}
Tween::~Tween() { stop(); }
void Tween::stop() { animator.reset(); }
void Tween::jump(float v)
{
    stop();
    const bool changed = current != v;
    current = goal = v;
    if (changed && frame) frame();
}
void Tween::set(float target, int ms, Curve curve, Kind kind)
{
    if (target == goal) return;
    const int length = duration(ms, kind);
    if (length <= 0 || host.getPeer() == nullptr) { jump(target); return; }
    stop();
    from = current;
    goal = target;
    animator = juce::ValueAnimatorBuilder {}
        .withDurationMs(length)
        .withEasing(curve == Curve::out ? outCurve() : inCurve())
        .withValueChangedCallback([this](float p)
        {
            current = p >= 1.0f ? goal : from + (goal - from) * p;
            if (frame) frame();
        })
        .build();
    animator->start();
}
void Tween::updateAt(double timestampMs)
{
    if (!animator) return;
    const auto running = *animator; // a frame may start the next transition; this one stays alive until it returns
    if (running.update(timestampMs) == juce::Animator::Status::finished && animator
        && animator->makeWeak().getKey() == running.makeWeak().getKey())
        animator.reset();
}

Sheen::Sheen(juce::Component& h, double crossingMs, double restMs) : host(h), crossing(crossingMs), rest(restMs) {}
void Sheen::setRunning(bool shouldRun)
{
    if (shouldRun == running()) return;
    started.reset();
    lastFrame.reset();
    if (shouldRun)
        vblank = std::make_unique<juce::VBlankAttachment>(&host, [this] { updateAt(juce::Time::getMillisecondCounterHiRes()); });
    else
    {
        vblank.reset();
        show({});
    }
}
void Sheen::updateAt(double now)
{
    if (!running()) return;
    if (duration(base) == 0) { show({}); return; }
    if (lastFrame && now - *lastFrame < 12.0) return; // every other frame of a 120 Hz display
    lastFrame = now;
    if (!started) started = now;
    const auto elapsed = std::fmod(now - *started, crossing + rest);
    show(elapsed < crossing ? std::optional<float>(static_cast<float>(elapsed / crossing)) : std::nullopt);
}
void Sheen::show(std::optional<float> next)
{
    if (next == shown) return;
    shown = next;
    host.repaint();
}

namespace
{
// One entry per component and state; it follows the component's life.
struct Fades final : juce::ComponentListener
{
    // A state that has never changed costs one float; its tween (and its vertical-blank hook) exists
    // only once the state has changed on screen.
    struct Entry
    {
        float settled = 0.0f;
        std::unique_ptr<Tween> tween;
    };
    std::map<std::pair<juce::Component*, State>, Entry> entries;

    float shown(juce::Component& c, State state, bool on)
    {
        const float target = on ? 1.0f : 0.0f;
        if (c.getPeer() == nullptr || !enabled()) return target; // renders and tests see final states
        const auto key = std::make_pair(&c, state);
        auto found = entries.find(key);
        if (found == entries.end())
        {
            const bool first = std::none_of(entries.begin(), entries.end(), [&c](const auto& e) { return e.first.first == &c; });
            if (first) c.addComponentListener(this);
            entries.emplace(key, Entry { target, nullptr });
            return target;
        }
        auto& entry = found->second;
        if (entry.tween == nullptr)
        {
            if (entry.settled == target) return target;
            auto* host = &c;
            entry.tween = std::make_unique<Tween>(c, [host] { host->repaint(); }, entry.settled);
        }
        auto& tween = *entry.tween;
        // Press lands at once and lifts with a fade, so a click always reads as a click.
        if (state == State::press && on) tween.jump(1.0f);
        else tween.set(target, fast, on ? Curve::out : Curve::in, Kind::colour);
        return tween.value();
    }
    void forget(juce::Component& c)
    {
        for (auto it = entries.begin(); it != entries.end();)
            it = it->first.first == &c ? entries.erase(it) : std::next(it);
        c.removeComponentListener(this);
    }
    void componentBeingDeleted(juce::Component& c) override { forget(c); }
    void componentParentHierarchyChanged(juce::Component& c) override { if (c.getPeer() == nullptr) forget(c); }
    static Fades& get() { static Fades instance; return instance; }
};
}

float shown(juce::Component& c, State state, bool on) { return Fades::get().shown(c, state, on); }
}

namespace composer::style::motion
{
namespace
{
class FadeOut final : public juce::Component
{
public:
    FadeOut(juce::Image picture, std::optional<juce::Rectangle<float>> opening = {})
        : image(std::move(picture)), window(opening)
    {
        setInterceptsMouseClicks(false, false);
        setOpaque(false);
    }
    // The new picture is taken once, after the caller's change has been laid out; from then on the
    // overlay is opaque and only blends two images, so heavy content underneath (waveforms, many
    // tracks) is not repainted on every frame.
    // The fade's clock starts once the after-picture exists: rendering a heavy view can take most of
    // the duration, and the fade would otherwise end before its first frame.
    void keepLive() { live = true; }
    void start(int ms, Curve curve)
    {
        juce::MessageManager::callAsync([self = juce::Component::SafePointer<FadeOut>(this), ms, curve]
        {
            if (self == nullptr) return;
            if (!self->live) self->takeAfter();
            self->opacity.set(0.0f, ms, curve);
        });
    }
    void takeAfter()
    {
        auto* parent = getParentComponent();
        if (parent == nullptr) return;
        setVisible(false);
        after = parent->createComponentSnapshot(getBounds(), true);
        setVisible(true);
        setOpaque(true);
        repaint();
    }
    void paint(juce::Graphics& g) override
    {
        if (after.isValid()) g.drawImage(after, getLocalBounds().toFloat());
        if (window)
        {
            // The new content shows through a window that grows from `window` to the whole area.
            const auto p = 1.0f - opacity.value();
            const auto all = getLocalBounds().toFloat();
            const auto hole = juce::Rectangle<float>(window->getX() + (all.getX() - window->getX()) * p,
                                                     window->getY() + (all.getY() - window->getY()) * p,
                                                     window->getWidth() + (all.getWidth() - window->getWidth()) * p,
                                                     window->getHeight() + (all.getHeight() - window->getHeight()) * p);
            g.excludeClipRegion(hole.getSmallestIntegerContainer());
        }
        g.setOpacity(opacity.value());
        g.drawImage(image, getLocalBounds().toFloat());
    }
private:
    void step()
    {
        repaint();
        if (opacity.value() > 0.0f) return;
        juce::MessageManager::callAsync([self = juce::Component::SafePointer<juce::Component>(this)]
        { if (self != nullptr) delete self.getComponent(); });
    }
    juce::Image image, after;
    bool live = false;
    std::optional<juce::Rectangle<float>> window;
    Tween opacity { *this, [this] { step(); }, 1.0f };
};
}

void crossFade(juce::Component& host, juce::Rectangle<int> area, int ms, Curve curve)
{
    area = area.getIntersection(host.getLocalBounds());
    if (area.isEmpty() || host.getPeer() == nullptr || duration(ms) == 0) return;
    auto* overlay = new FadeOut(host.createComponentSnapshot(area, true));
    overlay->setBounds(area);
    host.addAndMakeVisible(overlay);
    overlay->start(ms, curve);
}

juce::Component* reveal(juce::Component& host, juce::Rectangle<int> area, juce::Rectangle<int> from, int ms)
{
    area = area.getIntersection(host.getLocalBounds());
    if (area.isEmpty() || host.getPeer() == nullptr || duration(ms) == 0) return nullptr;
    const auto opening = (from.getIntersection(area) - area.getPosition()).toFloat();
    auto* overlay = new FadeOut(host.createComponentSnapshot(area, true),
                                opening.isEmpty() ? std::nullopt : std::optional<juce::Rectangle<float>>(opening));
    overlay->setBounds(area);
    host.addAndMakeVisible(overlay);
    overlay->start(ms, Curve::out);
    return overlay;
}

void showLive(juce::Component* overlay)
{
    if (auto* fade = dynamic_cast<FadeOut*>(overlay)) fade->keepLive();
}
}

namespace composer::style::motion
{
namespace
{
struct Entrances final : juce::ComponentListener
{
    std::map<juce::Component*, std::unique_ptr<Tween>> fading;
    void start(juce::Component& c)
    {
        if (c.getPeer() == nullptr || duration(base) == 0) { c.setAlpha(1.0f); return; }
        auto& tween = fading[&c];
        if (tween == nullptr)
        {
            c.addComponentListener(this);
            auto* host = &c;
            tween = std::make_unique<Tween>(c, [host] { host->setAlpha(Entrances::get().alphaOf(*host)); }, 0.0f);
        }
        tween->jump(0.0f);
        c.setAlpha(0.0f);
        tween->set(1.0f, base);
    }
    float alphaOf(juce::Component& c) const
    {
        const auto it = fading.find(&c);
        return it == fading.end() ? 1.0f : it->second->value();
    }
    void componentBeingDeleted(juce::Component& c) override
    {
        c.removeComponentListener(this);
        fading.erase(&c);
    }
    static Entrances& get() { static Entrances instance; return instance; }
};
}

void fadeIn(juce::Component& c) { Entrances::get().start(c); }
}
