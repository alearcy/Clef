// D143: the playhead's clock against engines of every block size, and the view that scrolls under the playhead.
#include "PlayheadMotion.h"
#include <cstdio>
#include <cstdlib>
#include <string>

using namespace composer;

namespace
{
int failures = 0;
void check(bool ok, const std::string& what)
{
    if (!ok) { std::printf("FAIL %s\n", what.c_str()); ++failures; }
}

// An engine whose position moves once per block, each block up to 2 ms late.
struct Engine
{
    double block, start = 0, position = 0;
    unsigned seed = 7;
    double at(double time) const
    {
        const auto index = std::floor(time / block);
        const auto late = static_cast<double>((static_cast<unsigned>(index) * 2654435761u) >> 24) / 256.0 * 0.002;
        return start + block * (time - index * block >= late ? index : std::max(0.0, index - 1));
    }
};

void evenSteps(double rate, int samples, double frames)
{
    const Engine engine { samples / rate };
    const auto name = std::to_string(samples) + " samples at " + std::to_string(static_cast<int>(rate)) + " Hz, "
                    + std::to_string(static_cast<int>(frames)) + " Hz display: ";
    PlayheadClock clock;
    const double frame = 1.0 / frames;
    double last = 0, least = 1, most = 0, lead = 0, lag = 0;
    bool jumped = false;
    for (int i = 0; i < static_cast<int>(20 * frames); ++i)
    {
        const auto time = i * frame, reported = engine.at(time);
        const auto reading = clock.at(time, reported, true);
        jumped = jumped || reading.jumpedFrom.has_value();
        if (time > 1.0)
        {
            const auto step = reading.seconds - last;
            least = std::min(least, step);
            most = std::max(most, step);
            lead = std::max(lead, reading.seconds - reported);
            lag = std::max(lag, reported - reading.seconds);
        }
        last = reading.seconds;
    }
    check(!jumped, name + "no jump while playing");
    check(least > frame * 0.9 && most < frame * 1.1, name + "steps within 10 % of the frame, " + std::to_string(least / frame) + " to " + std::to_string(most / frame));
    check(lead <= 0.05 + 1e-9 && lag <= 0.05, name + "within 50 ms of the engine, " + std::to_string(lead) + " / " + std::to_string(lag));
}

void clockEdges()
{
    PlayheadClock clock;
    const double frame = 1.0 / 144.0;
    double time = 0;
    check(clock.at(time, 3.25, false).seconds == 3.25, "stopped: the transport position");
    // Play waits for the first block.
    for (int i = 0; i < 40; ++i) check(clock.at(time += frame, 3.25, true).seconds == 3.25, "start: still until the engine moves");
    double engine = 3.25, shown = 0;
    const auto play = [&](double seconds)
    {
        bool jumped = false;
        for (const auto until = time + seconds; time < until;)
        {
            time += frame;
            engine += frame;
            const auto reading = clock.at(time, engine, true);
            jumped = jumped || reading.jumpedFrom.has_value();
            shown = reading.seconds;
        }
        return jumped;
    };
    check(!play(2.0) && std::abs(shown - engine) < 0.02, "playing: with the engine");

    // A locate and a loop wrap land at once and say where the playhead was.
    for (const auto to : { 40.0, 1.0, engine - 0.5 })
    {
        const auto from = shown;
        engine = to;
        const auto reading = clock.at(time += frame, engine, true);
        check(reading.seconds == to && reading.jumpedFrom && std::abs(*reading.jumpedFrom - from) < 1e-9, "a jump lands at once");
        shown = reading.seconds;
        check(!play(1.0), "after a jump: playing again");
    }

    // A stalled device holds the playhead 50 ms on; when it resumes the playhead never steps back.
    const auto stalled = engine;
    double last = shown;
    for (int i = 0; i < 288; ++i)
    {
        const auto reading = clock.at(time += frame, engine, true);
        check(reading.seconds >= last && reading.seconds <= stalled + 0.05 + 1e-9, "stalled: held within 50 ms");
        last = reading.seconds;
    }
    for (int i = 0; i < 288; ++i)
    {
        const auto reading = clock.at(time += frame, engine += frame, true);
        check(reading.seconds >= last && !reading.jumpedFrom, "resumed: never backwards");
        last = reading.seconds;
    }
    // A busy message thread: one long frame, the engine kept going.
    shown = last;
    engine += 0.7;
    const auto late = clock.at(time += 0.7, engine, true);
    check(!late.jumpedFrom && std::abs(late.seconds - engine) < 0.05, "a long frame is not a locate");
    check(clock.at(time += frame, 9.5, false).seconds == 9.5, "stop: exactly the transport position");
}

struct View
{
    ScrollFollow follow;
    ScrollFollow::Axis axis { 100, 0, 1001, 0, {} };
    double time = 0;
    // One 144 Hz frame with the playhead `step` px further.
    bool frame(double step, ScrollFollow::Jump jump = ScrollFollow::Jump::none, bool held = false, double glide = 0.25)
    {
        axis.playhead += step;
        const auto to = follow.next(axis, time += 1.0 / 144.0, glide, [](float p) { return p; }, jump, held);
        if (to) axis.view = *to;
        return to.has_value();
    }
    double offset() const { return axis.playhead - axis.view; }
};

void scrolling()
{
    using Jump = ScrollFollow::Jump;
    View v;
    while (v.axis.playhead < 498) check(!v.frame(0.55) && v.axis.view == 0, "before the centre the view stays");
    for (int i = 0; i < 2000; ++i)
    {
        const auto view = v.axis.view;
        v.frame(0.55);
        check(v.axis.view >= view && v.axis.view - view <= 1.0, "at the centre the music scrolls by single pixels");
        check(i < 5 || (v.follow.pinned() && std::round(v.axis.playhead) - v.axis.view == 500), "at the centre the playhead keeps its pixel");
    }
    // Back by hand: the view is the composer's, however far the playhead goes.
    v.follow.pause();
    v.axis.view -= 120;
    for (int i = 0; i < 1000; ++i) check(!v.frame(0.55), "paused: the view stays");
    // Ahead by hand: it resumes when the playhead reaches the centre, without a jump.
    v.follow.pause();
    v.axis.view = std::round(v.axis.playhead) - 300;
    double before = v.axis.view;
    int frames = 0;
    while (v.follow.paused() && frames++ < 1000) { before = v.axis.view; v.frame(0.55); }
    check(v.follow.pinned() && std::abs(v.axis.view - before) <= 1.0 && frames > 300, "paused: resumes at the centre");
    // A scroll by hand across the centre in one step is not the playhead reaching it.
    v.follow.pause();
    v.axis.view = v.axis.playhead - 480;
    v.frame(0.55);
    v.axis.view -= 60;
    v.frame(0.55);
    check(v.follow.paused(), "paused: a scroll across the centre does not resume");
    // Play resumes: right of the centre the view glides, 250 ms, without overshoot.
    v.follow.restart();
    v.axis.view = std::round(v.axis.playhead) - 900;
    double offset = v.offset();
    frames = 0;
    while (!v.follow.pinned() && frames++ < 200)
    {
        v.frame(0.55);
        check(v.offset() <= offset + 1.5 && v.offset() >= 499, "glide: towards the centre");
        offset = v.offset();
    }
    check(frames >= 35 && frames <= 38, "glide: 250 ms");
    // Reduce Motion lands at once. A locate out of view, both ways; left of the centre in view it stays.
    v.frame(5000, Jump::locate, false, 0);
    check(v.follow.pinned() && std::abs(v.offset() - 500) <= 0.5, "locate ahead, no motion: centred at once");
    v.frame(-3000, Jump::locate, false, 0);
    check(v.follow.pinned() && std::abs(v.offset() - 500) <= 0.5, "locate back, no motion: centred at once");
    v.frame(-200, Jump::locate, false, 0);
    check(!v.follow.pinned() && std::abs(v.offset() - 300) <= 0.5, "locate left of the centre: the view stays");
    // The start of the project.
    v.axis.playhead = 30;
    v.frame(0, Jump::locate, false, 0);
    check(v.axis.view == 0, "locate at the start: the view cannot go further left");

    // A mouse button held on the music.
    View h;
    h.axis.playhead = 5000;
    h.frame(0, Jump::none, false, 0);
    const auto held = h.axis.view;
    for (int i = 0; i < 100; ++i) h.frame(0.55, Jump::none, true);
    check(h.axis.view == held, "held: the view stays");
    for (int i = 0; i < 60; ++i) h.frame(0.55);
    check(h.follow.pinned(), "released: it follows again");
    h.follow.pause();
    for (int i = 0; i < 100; ++i) h.frame(0.55, Jump::none, true);
    h.frame(0.55);
    check(h.follow.paused(), "released after a scroll by hand: still paused");

    // Loops: one that fits scrolls until it is wholly visible, then stays; a wide one returns at every pass.
    for (const double length : { 400.0, 900.0, 3000.0 })
    {
        View l;
        l.axis.playhead = 5000;
        double lastView = -1;
        bool stayed = true;
        for (int pass = 0; pass < 4; ++pass)
        {
            for (int i = 0; i * 2.0 < length; ++i)
            {
                l.axis.loop = std::pair { 5000.0, 5000.0 + length };
                l.frame(i == 0 ? 0.0 : 2.0, i == 0 && pass > 0 ? Jump::wrap : Jump::none, false, 0);
                check(l.offset() >= -1 && l.offset() <= 1002, "loop: the playhead is in view");
                if (pass >= 2 && l.axis.view != lastView) stayed = false;
                lastView = l.axis.view;
            }
            l.axis.playhead = 5000;
        }
        check(stayed == (length <= 1001), "loop: " + std::to_string(static_cast<int>(length)) + " px in 1001");
    }
}
}

int main()
{
    for (const double rate : { 44100.0, 48000.0, 96000.0 })
        for (const int samples : { 64, 128, 256, 512, 1024, 2048 })
            for (const double frames : { 60.0, 120.0, 144.0 }) evenSteps(rate, samples, frames);
    clockEdges();
    scrolling();
    std::printf(failures == 0 ? "PlayheadMotion: all checks passed\n" : "PlayheadMotion: %d checks failed\n", failures);
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
