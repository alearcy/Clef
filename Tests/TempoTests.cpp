// D139: the tempo analysis on synthetic click tracks (Spec D139 › Acceptance): Constant, Sections, Follow, rounding.
#include "TempoAnalysis.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>

using namespace composer::tempoAnalysis;

namespace
{
int failures = 0;
void check(bool ok, const char* what, double value)
{
    std::printf("%s %-58s %.4f\n", ok ? "ok  " : "FAIL", what, value);
    if (!ok) ++failures;
}

// Clicks at the beats of tempo(beat) BPM from `start`, the first of every bar of four accented, with ±3 ms jitter.
std::vector<double> clicks(int count, double start, const std::function<double(int)>& tempo, Events& events)
{
    std::vector<double> truth;
    unsigned state = 12345;
    auto time = start;
    for (int k = 0; k < count; ++k)
    {
        truth.push_back(time);
        state = state * 1664525u + 1013904223u;
        const auto jitter = ((state >> 8) / 16777216.0 - 0.5) * 0.006;
        events.push_back({ time + jitter, k % 4 == 0 ? 1.0f : 0.6f });
        time += 60.0 / tempo(k);
    }
    return truth;
}

std::vector<double> fromDownbeat(const Beats& beats)
{
    std::vector<double> t;
    for (size_t k = static_cast<size_t>(beats.downbeat); k < beats.times.size(); ++k) t.push_back(beats.times[k] - beats.times[static_cast<size_t>(beats.downbeat)]);
    return t;
}

double worstMiss(const std::vector<double>& found, const std::vector<double>& truth)
{
    double worst = 0;
    for (const auto t : truth)
    {
        double nearest = 1e9;
        for (const auto f : found) nearest = std::min(nearest, std::abs(f - t));
        worst = std::max(worst, nearest);
    }
    return worst;
}
}

int main()
{
    {
        Events events;
        const auto truth = clicks(256, 0.37, [](int k) { return 80.0 + 2.0 * std::sin(2 * M_PI * k / 32.0); }, events);
        const auto beats = analyse(events, {}, {}, truth.back() + 1.0, 4);
        check(beats.times.size() == truth.size(), "80 BPM ±2: every beat found", static_cast<double>(beats.times.size()));
        check(worstMiss(beats.times, truth) < 0.01, "80 BPM ±2: beats on the clicks (s)", worstMiss(beats.times, truth));
        check(beats.downbeat == 0, "80 BPM ±2: downbeat on the accent", beats.downbeat);
        const auto f = fit(fromDownbeat(beats), Mode::constant, true, 4);
        check(std::abs(f.exactBpm - 80.0) < 0.05, "Constant: 80 BPM within 0.05", f.exactBpm);
        check(f.rounded && f.bpm == 80.0 && f.points.size() == 1, "Constant: rounded to 80", f.bpm);
        check(f.spread > 1.0 && f.spread < 3.0, "Constant: spread about ±2 BPM", f.spread);
        std::printf("     %s\n", summary(f, Mode::constant, 4, 4, beats.times[0]).c_str());
    }
    {
        Events events;
        const auto truth = clicks(192, 0.5, [](int k) { return k < 96 ? 90.0 : 120.0; }, events);
        const auto beats = analyse(events, {}, {}, truth.back() + 1.0, 4);
        check(worstMiss(beats.times, truth) < 0.01, "90 -> 120: beats on the clicks (s)", worstMiss(beats.times, truth));
        const auto f = fit(fromDownbeat(beats), Mode::sections, true, 4);
        const auto change = f.points.size() == 2 ? f.points[1].beat + beats.downbeat : -1.0;
        check(f.sections == 2 && std::abs(change - 96) <= 1.0, "Sections: split at the change within one beat", change);
        check(f.points.size() == 2 && f.points[0].bpm == 90 && f.points[1].bpm == 120, "Sections: 90 and 120 BPM",
              f.points.size() == 2 ? f.points[1].bpm : 0.0);
        const auto steady = fit(fromDownbeat(beats), Mode::constant, true, 4);
        check(steady.sections == 1, "Constant: one tempo for the whole range", steady.sections);
        std::printf("     %s\n", summary(f, Mode::sections, 4, 4, beats.times[0]).c_str());
    }
    {
        Events events;
        const auto truth = clicks(200, 0.2, [](int k) { return 80.0 + 30.0 * k / 200.0 + 3.0 * std::sin(2 * M_PI * k / 24.0); }, events);
        const auto beats = analyse(events, {}, {}, truth.back() + 1.0, 4);
        const auto t = fromDownbeat(beats);
        const auto f = fit(t, Mode::follow, false, 4);
        double worst = 0;
        for (size_t k = 0; k < t.size(); ++k) worst = std::max(worst, std::abs(f.offset + f.grid[k] - t[k]));
        check(worst <= 0.020, "Follow: every beat within 20 ms (s)", worst);
        check(f.points.size() == t.size(), "Follow: a tempo point per beat", static_cast<double>(f.points.size()));
    }
    {
        Events events;
        const auto truth = clicks(300, 0.1, [](int) { return 79.6; }, events);
        const auto f = fit(fromDownbeat(analyse(events, {}, {}, truth.back() + 1.0, 4)), Mode::constant, true, 4);
        check(!f.rounded && std::abs(f.bpm - 79.6) < 0.02 && !f.roundingNote.empty(), "Constant: 79.6 over 300 beats is not rounded", f.bpm);
        std::printf("     %s\n", f.roundingNote.c_str());
    }
    {
        const std::vector<composer::conductor::Point> ramp { { 0, 60, 0.0f }, { 4, 120, 1.0f } };
        double stepped = 0;
        for (int j = 0; j < 16; ++j) stepped += 0.25 * 60.0 / (60.0 + 60.0 * j / 16.0);
        check(std::abs(secondsAt(ramp, 4) - stepped) < 1e-9 && std::abs(secondsAt(ramp, 6) - secondsAt(ramp, 4) - 1.0) < 1e-9,
              "a ramp in Tracktion's quarter-beat steps, then a hold", secondsAt(ramp, 4));
    }
    std::printf(failures ? "%d failed\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
