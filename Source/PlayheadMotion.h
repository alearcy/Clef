#pragma once
#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <utility>

// D143: how the playhead moves on screen and how a view scrolls under it. Plain arithmetic on the message thread;
// the audio thread is only read, through the position the caller passes in.
namespace composer
{
// The engine's position moves once per audio block. The clock runs with the display between two blocks and leans
// gently on the engine, so the steps are even at any buffer size.
class PlayheadClock
{
public:
    struct Reading
    {
        double seconds = 0;
        std::optional<double> jumpedFrom; // a locate or a loop wrap: where the playhead was
    };
    // `frame` is the display frame's time and `engine` the position the engine reports, both in seconds.
    Reading at(double frame, double engine, bool rolling)
    {
        const auto delta = std::max(0.0, frame - lastFrame);
        lastFrame = frame;
        if (!rolling || !running)
        {
            running = rolling;
            moving = false;
            return { land(frame, engine), {} };
        }
        if (!moving)
        {
            // Play waits for the first block: the playhead leaves with the engine.
            moving = engine != reported;
            return { land(frame, engine), {} };
        }
        // A stalled engine holds the playhead; a late frame does not, when the engine went on meanwhile.
        const auto limit = reported + lead();
        const bool stalled = frame - delta - changedAt > lead();
        const auto predicted = stalled ? shown : engine != reported ? shown + delta : std::max(shown, std::min(shown + delta, limit));
        if (engine != reported)
        {
            // More than the frame's own time in one move: that is the block's length.
            step = engine - reported > delta * 1.5 ? std::min(engine - reported, longestBlock) : 0.0;
            reported = engine;
            changedAt = frame;
        }
        const auto target = engine + std::min(frame - changedAt, lead()) - trail;
        if (std::abs(target - predicted) > lead() + trail + 0.01)
        {
            const auto from = shown;
            step = 0;
            return { land(frame, engine), from };
        }
        const auto lean = 1.0 - std::exp(-delta / settle);
        shown = std::max(shown, std::min(predicted + (target - predicted) * lean, engine + lead()));
        return { shown, {} };
    }

private:
    // How far past the last reported position the playhead may run: 50 ms, or one block when a block is longer.
    double lead() const { return std::max(0.05, step * 1.05); }
    double land(double frame, double engine)
    {
        reported = shown = engine;
        changedAt = frame;
        return shown;
    }
    static constexpr double trail = 0.01;        // the engine reports a block before it is heard
    static constexpr double settle = 0.5;        // seconds to close most of a difference with the engine
    static constexpr double longestBlock = 0.2;
    double lastFrame = 0, reported = 0, changedAt = 0, shown = 0, step = 0;
    bool running = false, moving = false;
};

// Continuous scrolling: the view that keeps the playhead at the centre, in whole pixels along the time axis.
class ScrollFollow
{
public:
    struct Axis
    {
        double playhead = 0, view = 0; // the playhead and the visible area's left edge
        int visible = 0;               // the visible area's width
        double least = 0;              // how far left the view goes
        std::optional<std::pair<double, double>> loop; // the active loop, while the playhead is in it
    };
    enum class Jump { none, wrap, locate };

    // Play, a locate or another view: follow again from where the playhead is.
    void restart() { state = State::free; last.reset(); }
    // A scroll by hand: the view is the composer's until the playhead reaches the centre.
    void pause() { state = State::paused; last.reset(); }
    bool paused() const { return state == State::paused; }
    // The playhead stands at the centre and the music scrolls.
    bool pinned() const { return state == State::pinned; }

    // Where the view goes at this frame; nothing while it stays. `held`: a mouse button is down on the music.
    std::optional<double> next(const Axis& axis, double frame, double glideSeconds,
                               const std::function<float(float)>& ease, Jump jump = Jump::none, bool held = false)
    {
        const double centre = axis.visible / 2;
        const double offset = axis.playhead - axis.view, wanted = std::max(axis.least, std::round(axis.playhead) - centre);
        if (jump == Jump::locate) restart();
        const auto before = std::exchange(last, std::pair { offset, axis.view });
        const bool reaches = std::abs(offset - centre) <= 1.0
                          || (before && before->second == axis.view && jump == Jump::none && before->first < centre && offset >= centre);
        const auto pin = [&] { state = State::pinned; return wanted; };
        if (held)
        {
            if (!paused()) state = State::free;
            return {};
        }
        if (paused()) return reaches ? std::optional(pin()) : std::nullopt;
        if (axis.loop && axis.loop->first >= axis.view - 1 && axis.loop->second <= axis.view + axis.visible + 1)
        {
            state = State::free;
            return {};
        }
        if (state == State::pinned || reaches) return pin();
        if (state == State::free)
        {
            if (offset >= 0 && offset < centre) return {};
            state = State::gliding;
            glideFrom = frame;
            glideGap = wanted - axis.view;
        }
        const auto progress = glideSeconds > 0 ? (frame - glideFrom) / glideSeconds : 1.0;
        if (progress >= 1.0) return pin();
        return std::round(wanted - glideGap * (1.0 - ease(static_cast<float>(progress))));
    }

private:
    enum class State { free, gliding, pinned, paused } state = State::free;
    std::optional<std::pair<double, double>> last; // the previous frame's offset and view
    double glideFrom = 0, glideGap = 0;
};
}
