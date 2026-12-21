// D139: the tempo of a transcribed part. See TempoAnalysis.h.
#include "TempoAnalysis.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numeric>

namespace composer::tempoAnalysis
{
namespace
{
constexpr double minBpm = 60, maxBpm = 180, priorBpm = 100;
constexpr int windowFrames = 600, windowHop = 100; // local tempo: 6 s stretches every second
constexpr double octaveCost = 1.5;                 // Viterbi: cost of a tempo change of one octave
constexpr double tightness = 100;                  // beat tracking: cost of an interval off the local period
constexpr double huberDelta = 0.015;               // seconds
constexpr double roundingTolerance = 0.030;        // seconds a rounded tempo may move the worst beat further
constexpr double sectionChange = 0.02;             // a tempo change of 2 % or more makes a new section
constexpr int sectionBars = 8;

double median(std::vector<double> v)
{
    if (v.empty()) return 0;
    const auto mid = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
    std::nth_element(v.begin(), mid, v.end());
    if (v.size() % 2 == 1) return *mid;
    return 0.5 * (*mid + *std::max_element(v.begin(), mid));
}

double prior(double bpm) { const auto x = std::log2(bpm / priorBpm); return std::exp(-0.5 * x * x); }

void normaliseMax(std::vector<float>& v)
{
    const auto peak = v.empty() ? 0.0f : *std::max_element(v.begin(), v.end());
    if (peak > 0) for (auto& x : v) x /= peak;
}

float valueAt(const std::vector<float>& curve, double seconds)
{
    const auto f = static_cast<long>(std::lround(seconds * frameRate));
    return f >= 0 && f < static_cast<long>(curve.size()) ? curve[static_cast<size_t>(f)] : 0.0f;
}

struct Line
{
    double a = 0, b = 0; // t = a + b·i
};

// Huber regression of t[i] against i over [s, e], by iteratively reweighted least squares.
Line huber(const std::vector<double>& t, int s, int e)
{
    std::vector<double> w(static_cast<size_t>(e - s + 1), 1.0);
    Line line;
    for (int iteration = 0; iteration < 30; ++iteration)
    {
        double sw = 0, sx = 0, sy = 0, sxx = 0, sxy = 0;
        for (int i = s; i <= e; ++i)
        {
            const auto wi = w[static_cast<size_t>(i - s)];
            sw += wi; sx += wi * i; sy += wi * t[static_cast<size_t>(i)];
            sxx += wi * i * i; sxy += wi * i * t[static_cast<size_t>(i)];
        }
        const auto det = sw * sxx - sx * sx;
        if (std::abs(det) < 1e-12) break;
        line.b = (sw * sxy - sx * sy) / det;
        line.a = (sy - line.b * sx) / sw;
        for (int i = s; i <= e; ++i)
        {
            const auto r = std::abs(t[static_cast<size_t>(i)] - line.a - line.b * i);
            w[static_cast<size_t>(i - s)] = r <= huberDelta ? 1.0 : huberDelta / r;
        }
    }
    return line;
}

double worst(const std::vector<double>& t, int s, int e, Line line)
{
    double result = 0;
    for (int i = s; i <= e; ++i) result = std::max(result, std::abs(t[static_cast<size_t>(i)] - line.a - line.b * i));
    return result;
}

// A section's written tempo (quarter-note BPM), rounded to a whole number when that moves no beat more than the
// tolerance further from the audio.
double sectionTempo(const std::vector<double>& t, int s, int e, double quarterPerBeat, bool roundWhole, Fit& fit, bool first)
{
    const auto line = huber(t, s, e);
    const auto exact = 60.0 / line.b * quarterPerBeat;
    if (first) fit.exactBpm = exact;
    if (!roundWhole || std::abs(exact - std::round(exact)) < 1e-9) return exact;
    const auto whole = std::round(exact);
    Line rounded { 0, 60.0 * quarterPerBeat / whole };
    std::vector<double> offsets;
    for (int i = s; i <= e; ++i) offsets.push_back(t[static_cast<size_t>(i)] - rounded.b * i);
    rounded.a = median(offsets);
    const auto extra = worst(t, s, e, rounded) - worst(t, s, e, line);
    if (extra <= roundingTolerance)
    {
        if (first) fit.rounded = true;
        return whole;
    }
    if (first)
    {
        char note[160];
        std::snprintf(note, sizeof note, "%.2f BPM kept: %.0f BPM would move a beat %.0f ms further from the audio", exact,
                      whole, extra * 1000.0);
        fit.roundingNote = note;
    }
    return exact;
}

double spreadOf(const std::vector<double>& t, double bpm, double quarterPerBeat)
{
    std::vector<double> deviations;
    for (size_t i = 0; i + 4 < t.size(); ++i)
        deviations.push_back(std::abs(240.0 * quarterPerBeat / (t[i + 4] - t[i]) - bpm));
    if (deviations.empty()) return 0;
    std::sort(deviations.begin(), deviations.end());
    return deviations[static_cast<size_t>(0.9 * static_cast<double>(deviations.size() - 1))];
}

// Least-squares line costs over index ranges, from prefix sums.
struct Costs
{
    std::vector<double> sx, sy, sxx, sxy, syy;
    explicit Costs(const std::vector<double>& t)
    {
        const auto n = t.size();
        sx.assign(n + 1, 0); sy = sxx = sxy = syy = sx;
        for (size_t i = 0; i < n; ++i)
        {
            const auto x = static_cast<double>(i), y = t[i];
            sx[i + 1] = sx[i] + x; sy[i + 1] = sy[i] + y; sxx[i + 1] = sxx[i] + x * x;
            sxy[i + 1] = sxy[i] + x * y; syy[i + 1] = syy[i] + y * y;
        }
    }
    double operator()(int s, int e) const // inclusive
    {
        const auto n = static_cast<double>(e - s + 1);
        const auto Sx = sx[static_cast<size_t>(e + 1)] - sx[static_cast<size_t>(s)], Sy = sy[static_cast<size_t>(e + 1)] - sy[static_cast<size_t>(s)];
        const auto Sxx = sxx[static_cast<size_t>(e + 1)] - sxx[static_cast<size_t>(s)], Sxy = sxy[static_cast<size_t>(e + 1)] - sxy[static_cast<size_t>(s)];
        const auto Syy = syy[static_cast<size_t>(e + 1)] - syy[static_cast<size_t>(s)];
        const auto vx = Sxx - Sx * Sx / n;
        if (vx <= 0) return 0;
        const auto cxy = Sxy - Sx * Sy / n;
        return std::max(0.0, Syy - Sy * Sy / n - cxy * cxy / vx);
    }
};

// Section starts (beat indices) by dynamic programming, then neighbours closer than sectionChange merged.
std::vector<int> sectionStarts(const std::vector<double>& t, int minimum)
{
    const auto n = static_cast<int>(t.size());
    if (n < 2 * minimum) return { 0 };
    std::vector<double> second;
    for (int i = 1; i + 1 < n; ++i) second.push_back(t[static_cast<size_t>(i + 1)] - 2 * t[static_cast<size_t>(i)] + t[static_cast<size_t>(i - 1)]);
    std::vector<double> deviation;
    const auto centre = median(second);
    for (const auto d : second) deviation.push_back(std::abs(d - centre));
    const auto sigma2 = std::max(9e-6, std::pow(1.4826 * median(deviation), 2) / 6.0);
    const auto penalty = 20.0 * sigma2 * std::log(static_cast<double>(n));
    const Costs cost(t);
    std::vector<double> best(static_cast<size_t>(n + 1), std::numeric_limits<double>::infinity());
    std::vector<int> from(static_cast<size_t>(n + 1), 0);
    best[0] = 0;
    for (int e = minimum; e <= n; ++e)         // a section ends before e
        for (int s = 0; s + minimum <= e; ++s) // and starts at s
        {
            if (!std::isfinite(best[static_cast<size_t>(s)])) continue;
            const auto total = best[static_cast<size_t>(s)] + cost(s, e - 1) + penalty;
            if (total < best[static_cast<size_t>(e)]) { best[static_cast<size_t>(e)] = total; from[static_cast<size_t>(e)] = s; }
        }
    std::vector<int> starts;
    for (int e = n; e > 0; e = from[static_cast<size_t>(e)]) starts.push_back(from[static_cast<size_t>(e)]);
    std::reverse(starts.begin(), starts.end());
    for (bool merged = true; merged && starts.size() > 1;)
    {
        merged = false;
        for (size_t j = 0; j + 1 < starts.size(); ++j)
        {
            const auto end = j + 2 < starts.size() ? starts[j + 2] - 1 : n - 1;
            const auto left = huber(t, starts[j], starts[j + 1] - 1), right = huber(t, starts[j + 1], end);
            if (std::abs(left.b - right.b) / std::min(left.b, right.b) < sectionChange)
            {
                starts.erase(starts.begin() + static_cast<std::ptrdiff_t>(j + 1));
                merged = true;
                break;
            }
        }
    }
    return starts;
}
}

std::vector<float> strengthCurve(const Events& events, double seconds)
{
    std::vector<float> curve(static_cast<size_t>(std::ceil(std::max(0.0, seconds) * frameRate)) + 1, 0.0f);
    constexpr double sigma = 0.02;
    for (const auto& [time, weight] : events)
    {
        const auto centre = time * frameRate;
        const auto lo = std::max(0L, static_cast<long>(std::floor(centre - 3 * sigma * frameRate)));
        const auto hi = std::min(static_cast<long>(curve.size()) - 1, static_cast<long>(std::ceil(centre + 3 * sigma * frameRate)));
        for (auto f = lo; f <= hi; ++f)
        {
            const auto d = (static_cast<double>(f) / frameRate - time) / sigma;
            curve[static_cast<size_t>(f)] += static_cast<float>(weight * std::exp(-0.5 * d * d));
        }
    }
    return curve;
}

std::vector<double> localPeriods(const std::vector<float>& curve)
{
    const auto n = static_cast<int>(curve.size());
    const auto shortest = static_cast<int>(std::floor(frameRate * 60.0 / maxBpm)), longest = static_cast<int>(std::ceil(frameRate * 60.0 / minBpm));
    const auto lags = longest - shortest + 1;
    std::vector<int> centres;
    for (int c = std::min(n / 2, windowFrames / 2); c < n || centres.empty(); c += windowHop)
    {
        centres.push_back(std::min(c, std::max(0, n - 1)));
        if (c >= n - windowFrames / 2) break;
    }
    std::vector<std::vector<double>> correlation(centres.size(), std::vector<double>(static_cast<size_t>(lags), 0.0));
    std::vector<std::vector<double>> score(centres.size(), std::vector<double>(static_cast<size_t>(lags), 0.0));
    std::vector<std::vector<int>> back(centres.size(), std::vector<int>(static_cast<size_t>(lags), 0));
    for (size_t w = 0; w < centres.size(); ++w)
    {
        const auto lo = std::max(0, centres[w] - windowFrames / 2), hi = std::min(n, centres[w] + windowFrames / 2);
        double mean = 0;
        for (int i = lo; i < hi; ++i) mean += curve[static_cast<size_t>(i)];
        mean /= std::max(1, hi - lo);
        double zero = 0;
        for (int i = lo; i < hi; ++i) zero += std::pow(curve[static_cast<size_t>(i)] - mean, 2);
        for (int l = 0; l < lags; ++l)
        {
            const auto lag = shortest + l;
            double sum = 0;
            for (int i = lo; i + lag < hi; ++i) sum += (curve[static_cast<size_t>(i)] - mean) * (curve[static_cast<size_t>(i + lag)] - mean);
            correlation[w][static_cast<size_t>(l)] = zero > 0 ? sum / zero : 0.0;
        }
        for (int l = 0; l < lags; ++l)
        {
            const auto lag = shortest + l;
            const auto emission = std::max(0.0, correlation[w][static_cast<size_t>(l)]) * prior(60.0 * frameRate / lag);
            if (w == 0) { score[w][static_cast<size_t>(l)] = emission; continue; }
            auto bestScore = -std::numeric_limits<double>::infinity();
            for (int k = 0; k < lags; ++k)
            {
                const auto s = score[w - 1][static_cast<size_t>(k)] - octaveCost * std::abs(std::log2(static_cast<double>(lag) / (shortest + k)));
                if (s > bestScore) { bestScore = s; back[w][static_cast<size_t>(l)] = k; }
            }
            score[w][static_cast<size_t>(l)] = bestScore + emission;
        }
    }
    std::vector<double> chosen(centres.size());
    auto l = static_cast<int>(std::max_element(score.back().begin(), score.back().end()) - score.back().begin());
    for (size_t w = centres.size(); w-- > 0;)
    {
        // Sub-frame lag by a parabola through the correlation.
        double offset = 0;
        const auto& r = correlation[w];
        if (l > 0 && l + 1 < lags)
        {
            const auto denominator = r[static_cast<size_t>(l - 1)] - 2 * r[static_cast<size_t>(l)] + r[static_cast<size_t>(l + 1)];
            if (denominator < 0) offset = std::clamp(0.5 * (r[static_cast<size_t>(l - 1)] - r[static_cast<size_t>(l + 1)]) / denominator, -0.5, 0.5);
        }
        chosen[w] = shortest + l + offset;
        if (w > 0) l = back[w][static_cast<size_t>(l)];
    }
    std::vector<double> periods(static_cast<size_t>(n));
    for (int f = 0; f < n; ++f)
    {
        size_t w = 0;
        while (w + 1 < centres.size() && centres[w + 1] <= f) ++w;
        if (w + 1 >= centres.size() || f <= centres[0]) periods[static_cast<size_t>(f)] = chosen[f <= centres[0] ? 0 : w];
        else
        {
            const auto x = static_cast<double>(f - centres[w]) / (centres[w + 1] - centres[w]);
            periods[static_cast<size_t>(f)] = chosen[w] + x * (chosen[w + 1] - chosen[w]);
        }
    }
    return periods;
}

std::vector<double> trackBeats(const std::vector<float>& curve, const std::vector<double>& periods)
{
    const auto n = static_cast<int>(curve.size());
    if (n < 2) return {};
    double mean = 0, variance = 0;
    for (const auto x : curve) mean += x;
    mean /= n;
    for (const auto x : curve) variance += (x - mean) * (x - mean);
    const auto scale = variance > 0 ? 1.0 / std::sqrt(variance / n) : 1.0;
    std::vector<double> score(static_cast<size_t>(n)), c(static_cast<size_t>(n));
    std::vector<int> back(static_cast<size_t>(n), -1);
    for (int t = 0; t < n; ++t)
    {
        c[static_cast<size_t>(t)] = curve[static_cast<size_t>(t)] * scale;
        const auto period = periods[static_cast<size_t>(t)];
        const auto lo = std::max(0, t - static_cast<int>(std::round(2 * period))), hi = t - static_cast<int>(std::round(period / 2));
        auto best = -std::numeric_limits<double>::infinity();
        for (int p = lo; p <= hi; ++p)
        {
            const auto x = std::log((t - p) / period);
            const auto s = score[static_cast<size_t>(p)] - tightness * x * x;
            if (s > best) { best = s; back[static_cast<size_t>(t)] = p; }
        }
        score[static_cast<size_t>(t)] = c[static_cast<size_t>(t)] + (std::isfinite(best) ? std::max(0.0, best) : 0.0);
        if (std::isfinite(best) && best <= 0) back[static_cast<size_t>(t)] = -1;
    }
    const auto lastPeriod = static_cast<int>(std::round(periods.back()));
    auto t = std::max(0, n - lastPeriod);
    for (int f = t; f < n; ++f) if (score[static_cast<size_t>(f)] > score[static_cast<size_t>(t)]) t = f;
    std::vector<int> frames;
    for (; t >= 0; t = back[static_cast<size_t>(t)]) frames.push_back(t);
    std::reverse(frames.begin(), frames.end());
    // Beats in silence at either end are dropped.
    std::vector<double> heights;
    for (const auto f : frames) heights.push_back(c[static_cast<size_t>(f)]);
    const auto floor = 0.1 * median(heights);
    while (!frames.empty() && c[static_cast<size_t>(frames.front())] < floor) frames.erase(frames.begin());
    while (!frames.empty() && c[static_cast<size_t>(frames.back())] < floor) frames.pop_back();
    std::vector<double> beats;
    for (const auto f : frames)
    {
        // The nearest peak of the curve, between frames by a parabola.
        auto peak = f;
        for (int k = std::max(1, f - 2); k <= std::min(n - 2, f + 2); ++k)
            if (curve[static_cast<size_t>(k)] > curve[static_cast<size_t>(peak)]) peak = k;
        double offset = 0;
        if (peak > 0 && peak + 1 < n)
        {
            const double a = curve[static_cast<size_t>(peak - 1)], b = curve[static_cast<size_t>(peak)], d = curve[static_cast<size_t>(peak + 1)];
            const auto denominator = a - 2 * b + d;
            if (denominator < 0) offset = std::clamp(0.5 * (a - d) / denominator, -0.5, 0.5);
        }
        beats.push_back((peak + offset) / frameRate);
    }
    return beats;
}

int downbeat(const std::vector<double>& beats, int beatsPerBar, const std::vector<float>& curve, const std::vector<float>& low)
{
    beatsPerBar = std::max(1, beatsPerBar);
    if (static_cast<int>(beats.size()) < beatsPerBar) return 0;
    int best = 0;
    auto bestScore = -1.0;
    for (int phase = 0; phase < beatsPerBar; ++phase)
    {
        double sum = 0;
        int count = 0;
        for (size_t k = static_cast<size_t>(phase); k < beats.size(); k += static_cast<size_t>(beatsPerBar), ++count)
            sum += valueAt(curve, beats[k]) + 2.0 * valueAt(low, beats[k]);
        const auto mean = count > 0 ? sum / count : 0.0;
        if (mean > bestScore + 1e-9) { bestScore = mean; best = phase; }
    }
    return best;
}

Beats analyse(const Events& attacks, const Events& notes, const Events& lowNotes, double seconds, int beatsPerBar)
{
    Beats result;
    result.beatsPerBar = std::max(1, beatsPerBar);
    float strongest = 0;
    for (const auto& event : attacks) strongest = std::max(strongest, event.second);
    Events weighted;
    double total = 0;
    for (const auto& [time, peak] : attacks)
    {
        weighted.push_back({ time, strongest > 0 ? peak / strongest : 0.0f });
        total += peak;
    }
    result.strength = seconds > 0 ? total / seconds : 0;
    auto curve = strengthCurve(weighted, seconds);
    normaliseMax(curve);
    auto noteCurve = strengthCurve(notes, seconds);
    normaliseMax(noteCurve);
    for (size_t i = 0; i < curve.size(); ++i) curve[i] += 0.5f * noteCurve[i];
    auto low = strengthCurve(lowNotes, seconds);
    normaliseMax(low);
    result.times = trackBeats(curve, localPeriods(curve));
    result.downbeat = downbeat(result.times, result.beatsPerBar, curve, low);
    return result;
}

double secondsAt(const std::vector<conductor::Point>& points, double beat)
{
    double seconds = 0;
    for (size_t i = 0; i < points.size(); ++i)
    {
        const auto& p = points[i];
        if (beat <= p.beat) break;
        const auto next = i + 1 < points.size() ? points[i + 1].beat : std::numeric_limits<double>::infinity();
        const auto end = std::min(beat, next);
        const auto span = end - p.beat;
        if (p.curve == 0.0f && i + 1 < points.size() && std::abs(points[i + 1].bpm - p.bpm) > 1e-9)
        {
            // As Tracktion's tempo sequence plays a ramp: steps of a quarter beat (1 to 100 of them), each at the
            // tempo the straight line has at its start.
            const auto whole = next - p.beat;
            const auto steps = static_cast<int>(std::clamp(4.0 * whole, 1.0, 100.0));
            const auto step = whole / steps;
            for (int j = 0; j < steps && j * step < span; ++j)
                seconds += 60.0 * std::min(step, span - j * step) / (p.bpm + (points[i + 1].bpm - p.bpm) * j / steps);
        }
        else seconds += 60.0 * span / p.bpm;
    }
    return seconds;
}

Fit fit(const std::vector<double>& t, Mode mode, bool roundWhole, int beatsPerBar, double q)
{
    Fit result;
    const auto n = static_cast<int>(t.size());
    if (n < 4) return result;
    if (mode == Mode::follow)
    {
        std::vector<double> g(static_cast<size_t>(n), 0.0);
        for (int k = 0; k + 1 < n; ++k)
        {
            std::vector<double> around;
            for (int j = std::max(0, k - 1); j <= std::min(n - 2, k + 1); ++j) around.push_back(t[static_cast<size_t>(j + 1)] - t[static_cast<size_t>(j)]);
            const auto step = median(around);
            const auto predicted = g[static_cast<size_t>(k)] + step;
            g[static_cast<size_t>(k + 1)] = predicted + 0.5 * (t[static_cast<size_t>(k + 1)] - predicted);
        }
        for (int k = 0; k < n; ++k)
        {
            const auto lo = std::max(0, k - 1), hi = std::min(n - 1, k + 1);
            const auto interval = (g[static_cast<size_t>(hi)] - g[static_cast<size_t>(lo)]) / (hi - lo);
            result.points.push_back({ k * q, 60.0 / interval * q, k + 1 < n ? 0.0f : 1.0f });
        }
        // Each beat's tempo corrected until the ramps put every beat where the smoothed grid has it.
        for (int iteration = 0; iteration < 30; ++iteration)
        {
            std::vector<double> at(static_cast<size_t>(n));
            for (int k = 0; k < n; ++k) at[static_cast<size_t>(k)] = secondsAt(result.points, k * q);
            for (int k = 0; k < n; ++k)
            {
                const auto lo = std::max(0, k - 1), hi = std::min(n - 1, k + 1);
                const auto played = at[static_cast<size_t>(hi)] - at[static_cast<size_t>(lo)], wanted = g[static_cast<size_t>(hi)] - g[static_cast<size_t>(lo)];
                if (wanted > 0) result.points[static_cast<size_t>(k)].bpm *= played / wanted;
            }
        }
        std::vector<double> tempi;
        for (const auto& p : result.points) tempi.push_back(p.bpm);
        result.exactBpm = result.bpm = median(tempi);
        const auto [lo, hi] = std::minmax_element(tempi.begin(), tempi.end());
        result.spread = 0.5 * (*hi - *lo);
    }
    else
    {
        const auto starts = mode == Mode::sections ? sectionStarts(t, std::max(4, sectionBars * beatsPerBar)) : std::vector<int> { 0 };
        for (size_t j = 0; j < starts.size(); ++j)
        {
            const auto end = j + 1 < starts.size() ? starts[j + 1] - 1 : n - 1;
            const auto bpm = sectionTempo(t, starts[j], end, q, roundWhole, result, j == 0);
            result.points.push_back({ starts[j] * q, bpm, 1.0f });
        }
        result.offset = huber(t, 0, (starts.size() > 1 ? starts[1] : n) - 1).a;
        result.bpm = result.points.front().bpm;
        result.sections = static_cast<int>(starts.size());
        result.spread = spreadOf(t, result.exactBpm, q);
    }
    for (int k = 0; k < n; ++k) result.grid.push_back(secondsAt(result.points, k * q));
    return result;
}

std::string summary(const Fit& fit, Mode mode, int numerator, int denominator, double downbeatSeconds)
{
    char text[256];
    const auto minutes = static_cast<int>(downbeatSeconds / 60.0);
    const auto rest = downbeatSeconds - 60.0 * minutes;
    std::string tempo;
    if (mode == Mode::follow)
    {
        std::snprintf(text, sizeof text, "follows the audio, %.1f BPM median (±%.1f)", fit.bpm, fit.spread);
        tempo = text;
    }
    else if (fit.sections > 1)
    {
        double lo = fit.points.front().bpm, hi = lo;
        for (const auto& p : fit.points) { lo = std::min(lo, p.bpm); hi = std::max(hi, p.bpm); }
        std::snprintf(text, sizeof text, "%d sections, %.1f to %.1f BPM", fit.sections, lo, hi);
        tempo = text;
    }
    else
    {
        std::snprintf(text, sizeof text, "%.1f BPM, steady within ±%.1f BPM", fit.exactBpm, fit.spread);
        tempo = text;
        if (fit.rounded) { std::snprintf(text, sizeof text, " → %.0f BPM", fit.bpm); tempo += text; }
    }
    std::snprintf(text, sizeof text, ", %d/%d, downbeat at %d:%05.2f", numerator, denominator, minutes, rest);
    return tempo + text;
}
}
