// D139: Dettato's note decoders (Apache-2.0, KobiMusic; modified: ported to C++). See DettatoNotes.h.
// Python's round() and numpy's round both round halves to even: std::nearbyint does the same.
#include "DettatoNotes.h"
#include "DettatoFrontEnd.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <map>
#include <numeric>
#include <tuple>

namespace composer::dettato
{
namespace
{
constexpr int keyCount = 88;

// numpy's round(v, decimals): scaled, rounded half to even, scaled back.
double roundTo(double v, int decimals)
{
    const auto scale = std::pow(10.0, decimals);
    return std::nearbyint(v * scale) / scale;
}

// Python's round(v, decimals): the decimal nearest the exact binary value (printf rounds the same way).
double pythonRound(double v, int decimals)
{
    char text[64];
    std::snprintf(text, sizeof text, "%.*f", decimals, v);
    return std::strtod(text, nullptr);
}

// transcriber.decode._refine, in float32 as numpy does it on float32 maps.
float refine(const float* p, int frames, int t, int l)
{
    const auto c = p[t * keyCount + l];
    const auto a = t > 0 ? p[(t - 1) * keyCount + l] : c;
    const auto b = t + 1 < frames ? p[(t + 1) * keyCount + l] : c;
    const auto den = 2.0f * (c - std::min(a, b));
    if (den <= 1e-6f) return 0.0f;
    return std::clamp((b - a) / den, -0.5f, 0.5f);
}

std::vector<uint8_t> peaks(const float* p, int frames, double threshold)
{
    std::vector<uint8_t> out(static_cast<size_t>(frames * keyCount));
    for (int t = 0; t < frames; ++t)
        for (int l = 0; l < keyCount; ++l)
        {
            const auto v = p[t * keyCount + l];
            const auto left = t > 0 ? p[(t - 1) * keyCount + l] : -1.0f;
            const auto right = t + 1 < frames ? p[(t + 1) * keyCount + l] : -1.0f;
            out[static_cast<size_t>(t * keyCount + l)] = v >= static_cast<float>(threshold) && v > left && v >= right;
        }
    return out;
}

struct Voice
{
    double onset, offset;
    int pitch;
};

// transcriber.decode.decode for one voice.
std::vector<Voice> decodeVoice(const float* on, const float* fr, const float* off, int frames, double onTh, const Thresholds& th)
{
    const auto onPeaks = peaks(on, frames, onTh), offPeaks = peaks(off, frames, th.offset);
    std::vector<uint8_t> low(static_cast<size_t>(frames * keyCount)), run;
    for (size_t i = 0; i < low.size(); ++i) low[i] = fr[i] < static_cast<float>(th.frame);
    run = low;
    for (int k = 1; k < th.lowFrames; ++k)
        for (int t = 0; t + k < frames; ++t)
            for (int l = 0; l < keyCount; ++l)
                run[static_cast<size_t>(t * keyCount + l)] &= low[static_cast<size_t>((t + k) * keyCount + l)];
    std::vector<Voice> notes;
    for (int l = 0; l < keyCount; ++l)
    {
        std::vector<int> ons, offs, lows;
        for (int t = 0; t < frames; ++t)
        {
            const auto i = static_cast<size_t>(t * keyCount + l);
            if (onPeaks[i]) ons.push_back(t);
            if (offPeaks[i]) offs.push_back(t);
            if (run[i]) lows.push_back(t);
        }
        if (ons.empty()) continue;
        if (th.suppression > 0 && ons.size() > 1)
        {
            std::vector<size_t> byStrength(ons.size());
            std::iota(byStrength.begin(), byStrength.end(), 0);
            std::stable_sort(byStrength.begin(), byStrength.end(), [&](size_t a, size_t b)
                             { return on[ons[a] * keyCount + l] > on[ons[b] * keyCount + l]; });
            std::vector<uint8_t> keep(ons.size(), 1);
            for (const auto oi : byStrength)
            {
                if (!keep[oi]) continue;
                for (size_t j = 0; j < ons.size(); ++j)
                    if (j != oi && std::abs(ons[j] - ons[oi]) <= th.suppression) keep[j] = 0;
            }
            std::vector<int> kept;
            for (size_t j = 0; j < ons.size(); ++j)
                if (keep[j]) kept.push_back(ons[j]);
            ons = kept;
        }
        const auto firstAtOrAfter = [frames](const std::vector<int>& v, int t)
        {
            const auto it = std::lower_bound(v.begin(), v.end(), t);
            return it == v.end() ? frames : *it;
        };
        for (size_t i = 0; i < ons.size(); ++i)
        {
            const auto t0 = ons[i];
            const auto u0 = t0 + static_cast<double>(refine(on, frames, t0, l));
            const auto next = i + 1 < ons.size() ? ons[i + 1] : frames;
            const auto endFrame = firstAtOrAfter(lows, t0 + 1), endOffset = firstAtOrAfter(offs, t0 + th.offsetStart);
            double u1;
            if (endOffset < frames && endOffset <= std::min(endFrame, next)) u1 = endOffset + static_cast<double>(refine(off, frames, endOffset, l));
            else if (endFrame <= next) u1 = endFrame - 0.5;
            else u1 = next + (next < frames ? static_cast<double>(refine(on, frames, next, l)) : 0.0);
            const auto onS = u0 * frameSeconds;
            notes.push_back({ onS, std::max(u1 * frameSeconds, onS + th.minDuration), lowestPitch + l });
        }
    }
    std::sort(notes.begin(), notes.end(), [](const Voice& a, const Voice& b)
              { return std::tie(a.onset, a.offset, a.pitch) < std::tie(b.onset, b.offset, b.pitch); });
    return notes;
}

float at(const float* m, int frames, int t, int l) { return m[std::clamp(t, 0, frames - 1) * keyCount + l]; }

void mapFeatures(const Maps& maps, int own, int other, int l, int a, int b, float* f)
{
    const auto T = maps.frames;
    const auto* on = maps.head(own);
    const auto* fr = maps.head(own + 1);
    const auto* off = maps.head(own + 2);
    const auto span = std::max(b - a, 1);
    int k = 0;
    for (int d = -2; d <= 2; ++d) f[k++] = at(on, T, a + d, l);
    for (int j = 0; j < 8; ++j) f[k++] = at(fr, T, a + (j * span) / 8, l);
    for (const int d : { 1, 3, 6, 12 }) f[k++] = at(fr, T, b - 1 + d, l);
    auto before = -std::numeric_limits<float>::infinity();
    for (int d = 1; d <= 5; ++d) before = std::max(before, a - d >= 0 ? at(fr, T, a - d, l) : 0.0f);
    f[k++] = before;
    float best = 0, pos = 0;
    const auto segEnd = std::min(b + 12, T);
    if (a + 1 < segEnd)
    {
        auto j = a + 1;
        for (int t = a + 1; t < segEnd; ++t)
            if (off[t * keyCount + l] > off[j * keyCount + l]) j = t;
        best = off[j * keyCount + l];
        pos = static_cast<float>(std::min(static_cast<double>(j - a) / span, 2.0));
    }
    f[k++] = best;
    f[k++] = pos;
    f[k++] = at(off, T, b - 1, l);
    const auto* oOn = maps.head(other);
    const auto* oFr = maps.head(other + 1);
    f[k++] = std::max({ at(oOn, T, a - 1, l), at(oOn, T, a, l), at(oOn, T, a + 1, l) });
    f[k++] = at(oFr, T, a, l);
    float mean = 0;
    for (int j = 0; j < 4; ++j) mean += at(oFr, T, a + (j * span) / 4, l);
    f[k++] = mean / 4.0f;
    f[k++] = own == 3 ? 1.0f : 0.0f;
    const auto* on1 = maps.head(0);
    for (const int dl : { -1, 1, -12, 12, 19, 24 })
    {
        const auto l2 = l + dl;
        f[k++] = l2 >= 0 && l2 < keyCount ? std::max({ at(on1, T, a - 1, l2), at(on1, T, a, l2), at(on1, T, a + 1, l2) }) : 0.0f;
    }
}

// evidence.features._std_q: standardised over the channels, quantised to steps of 1/32; returns log(sd).
float standardiseQuantise(const std::vector<float>& x, float* out)
{
    double sum = 0;
    for (const auto v : x) sum += v;
    const auto mean = sum / static_cast<double>(x.size());
    double var = 0;
    for (const auto v : x) var += (v - mean) * (v - mean);
    const auto sd = std::sqrt(var / static_cast<double>(x.size())) + 1e-6;
    for (size_t i = 0; i < x.size(); ++i)
        out[i] = static_cast<float>(std::nearbyint(std::clamp((x[i] - mean) / sd, -3.96, 3.96) * 32.0)) / 32.0f;
    return static_cast<float>(std::log(sd));
}

std::vector<float> softmax(const float* x, int n)
{
    std::vector<float> p(static_cast<size_t>(n));
    const auto top = *std::max_element(x, x + n);
    double sum = 0;
    for (int i = 0; i < n; ++i) sum += p[static_cast<size_t>(i)] = std::exp(x[i] - top);
    for (auto& v : p) v = static_cast<float>(v / sum);
    return p;
}

// evidence.model._box_argmax on one row: the bin whose ±half neighbourhood holds the most probability.
int boxArgmax(const std::vector<float>& p, int half)
{
    const auto n = static_cast<int>(p.size());
    int best = 0;
    double bestSum = -1;
    for (int k = 0; k < n; ++k)
    {
        double s = 0;
        for (int j = std::max(0, k - half); j <= std::min(n - 1, k + half); ++j) s += p[static_cast<size_t>(j)];
        if (s > bestSum) { bestSum = s; best = k; }
    }
    return best;
}

float sigmoid(float x) { return 1.0f / (1.0f + std::exp(-x)); }

// evidence.model.DUR_CENT and the duration-agreement matrix of Repairer._dur_matrix.
struct Durations
{
    std::array<float, 128> centre {};
    std::vector<float> agree; // [i][j]
    Durations()
    {
        std::array<double, 129> edges {};
        for (int i = 0; i <= 128; ++i) edges[static_cast<size_t>(i)] = std::exp(std::log(0.01) + (std::log(16.0) - std::log(0.01)) * i / 128);
        for (int i = 0; i < 128; ++i) centre[static_cast<size_t>(i)] = static_cast<float>(std::sqrt(edges[static_cast<size_t>(i)] * edges[static_cast<size_t>(i + 1)]));
        agree.resize(128 * 128);
        for (int i = 0; i < 128; ++i)
            for (int j = 0; j < 128; ++j)
            {
                const auto tol = std::max(0.2f * centre[static_cast<size_t>(i)], 0.05f);
                agree[static_cast<size_t>(i * 128 + j)] = std::abs(centre[static_cast<size_t>(j)] - centre[static_cast<size_t>(i)]) <= tol;
            }
    }
};
const Durations& durations()
{
    static const Durations d;
    return d;
}
}

std::vector<RawNote> decodeNotes(const Maps& maps, const Thresholds& th)
{
    std::vector<RawNote> rows;
    for (int slot = 1; slot <= 2; ++slot)
    {
        const auto onTh = slot == 1 ? th.onset : th.secondVoice;
        if (onTh <= 0) continue;
        const auto base = slot == 1 ? 0 : 3;
        const auto* on = maps.head(base);
        for (const auto& v : decodeVoice(on, maps.head(base + 1), maps.head(base + 2), maps.frames, onTh, th))
        {
            const auto t = std::clamp(static_cast<int>(std::nearbyint(v.onset / frameSeconds)), 0, maps.frames - 1);
            rows.push_back({ v.onset, v.offset, v.pitch, on[t * keyCount + v.pitch - 21], slot });
        }
    }
    std::stable_sort(rows.begin(), rows.end(), [](const RawNote& a, const RawNote& b)
                     { return std::tie(a.onset, a.offset, a.pitch) < std::tie(b.onset, b.offset, b.pitch); });
    return rows;
}

std::vector<float> evidence(const Maps& maps, const States& hidden, const std::vector<RawNote>& notes)
{
    const auto T = maps.frames;
    std::vector<float> out(notes.size() * evidenceWidth);
    std::vector<float> atRow(stateWidth), meanRow(stateWidth);
    std::map<int, std::vector<size_t>> byLane;
    for (size_t i = 0; i < notes.size(); ++i) byLane[notes[i].pitch - 21].push_back(i);
    std::vector<float> prefix;
    for (const auto& [l, members] : byLane)
    {
        // gather_hidden: cumulative sums along time from frame 0, kept in float32 as torch keeps them.
        prefix.assign(static_cast<size_t>(T + 1) * stateWidth, 0.0f);
        std::vector<double> running(stateWidth);
        for (int t = 0; t < T; ++t)
        {
            const auto* h = hidden.at(t, l);
            for (int c = 0; c < stateWidth; ++c)
                prefix[static_cast<size_t>(t + 1) * stateWidth + c] = static_cast<float>(running[static_cast<size_t>(c)] += static_cast<double>(h[c]));
        }
        for (const auto i : members)
        {
            const auto& n = notes[i];
            const auto a = std::clamp(static_cast<int>(std::nearbyint(n.onset / frameSeconds)), 0, T - 1);
            const auto b = std::clamp(static_cast<int>(std::nearbyint(n.offset / frameSeconds)), a + 1, T);
            auto* row = &out[i * evidenceWidth];
            mapFeatures(maps, n.slot == 1 ? 0 : 3, n.slot == 1 ? 3 : 0, l, a, b, row);
            const auto* h = hidden.at(a, l);
            const auto span = static_cast<float>(std::max(b - a, 1));
            for (int c = 0; c < stateWidth; ++c)
            {
                atRow[static_cast<size_t>(c)] = static_cast<float>(h[c]);
                meanRow[static_cast<size_t>(c)] = (prefix[static_cast<size_t>(b) * stateWidth + c] - prefix[static_cast<size_t>(a) * stateWidth + c]) / span;
            }
            row[31] = standardiseQuantise(atRow, row + 33);
            row[32] = standardiseQuantise(meanRow, row + 33 + stateWidth);
            for (int k = 0; k < 33; ++k) row[k] = static_cast<float>(static_cast<_Float16>(row[k])); // stored as float16
        }
    }
    return out;
}

std::vector<RepairNote> repairInputs(const std::vector<RawNote>& raw, std::vector<int>& order)
{
    std::vector<RepairNote> notes(raw.size());
    for (size_t i = 0; i < raw.size(); ++i)
    {
        auto& n = notes[i];
        n.pitch = raw[i].pitch;
        const auto x = (static_cast<double>(raw[i].confidence) - 0.25) / 0.75;
        n.velocity = static_cast<int>(std::clamp(std::nearbyint(1 + 126 * x), 1.0, 127.0));
        const auto onset = roundTo(raw[i].onset, 4);
        n.onset = static_cast<float>(onset);
        n.offset = static_cast<float>(std::max(roundTo(raw[i].offset, 4), onset + 1e-3));
    }
    order.resize(raw.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b)
                     { return std::tie(notes[static_cast<size_t>(a)].onset, notes[static_cast<size_t>(a)].pitch)
                              < std::tie(notes[static_cast<size_t>(b)].onset, notes[static_cast<size_t>(b)].pitch); });
    std::vector<RepairNote> sorted;
    for (const auto i : order) sorted.push_back(notes[static_cast<size_t>(i)]);
    return sorted;
}

std::vector<RepairBatch> repairBatches(const std::vector<RepairNote>& k, const std::vector<float>& ev)
{
    std::vector<RepairBatch> out;
    if (k.empty()) return out;
    double end = 0;
    for (const auto& n : k) end = std::max(end, static_cast<double>(n.offset));
    const auto lower = [&](double t)
    { return static_cast<int>(std::lower_bound(k.begin(), k.end(), t, [](const RepairNote& n, double v) { return n.onset < v; }) - k.begin()); };
    for (double t0 = 0; t0 < end + repairWindow; t0 += repairWindow)
    {
        const auto lo = lower(t0), hi = lower(t0 + repairWindow);
        if (hi <= lo || hi - lo > 4096) continue;
        RepairBatch b;
        b.start = t0;
        b.first = lo;
        b.count = hi - lo;
        for (int i = lo; i < hi; ++i)
        {
            const auto& n = k[static_cast<size_t>(i)];
            b.instrument.push_back(0);
            b.pitch.push_back(n.pitch);
            b.velocity.push_back(n.velocity);
            b.onset.push_back(n.onset - static_cast<float>(t0));
            b.duration.push_back(std::max(n.offset - n.onset, 0.0f));
            b.mask.push_back(1);
        }
        b.evidence.assign(ev.begin() + static_cast<std::ptrdiff_t>(lo) * evidenceWidth, ev.begin() + static_cast<std::ptrdiff_t>(hi) * evidenceWidth);
        // evidence.model.context_features
        const auto N = b.count;
        b.context.assign(static_cast<size_t>(N * contextWidth), 0.0f);
        constexpr float big = 10.0f;
        const auto sl = [](float x) { return static_cast<float>((x > 0) - (x < 0)) * std::log1p(std::abs(x) * 20.0f); };
        for (int q = 0; q < N; ++q)
        {
            const auto onq = b.onset[static_cast<size_t>(q)];
            float prevGap = big, nextGap = big, prevOff = 0;
            int prevIndex = 0;
            float chord = 0, dens = 0, densInst = 0, near = 0;
            for (int j = 0; j < N; ++j)
            {
                const auto dt = b.onset[static_cast<size_t>(j)] - onq;
                const auto same = b.pitch[static_cast<size_t>(j)] == b.pitch[static_cast<size_t>(q)] && j != q;
                if (same && dt <= 0 && -dt < prevGap) { prevGap = -dt; prevIndex = j; }
                if (same && dt > 0 && dt < nextGap) nextGap = dt;
                const auto adt = std::abs(dt);
                chord += adt < 0.035f;
                dens += adt < 0.5f;
                densInst += adt < 0.5f;
                near += adt < 0.25f && same;
            }
            prevOff = b.onset[static_cast<size_t>(prevIndex)] + b.duration[static_cast<size_t>(prevIndex)];
            const auto prevGapOff = prevGap < big ? onq - prevOff : big;
            const auto nextOverlap = nextGap < big ? (onq + b.duration[static_cast<size_t>(q)]) - (onq + nextGap) : -big;
            auto* c = &b.context[static_cast<size_t>(q * contextWidth)];
            c[0] = sl(prevGap); c[1] = sl(prevGapOff); c[2] = sl(nextGap); c[3] = sl(nextOverlap);
            c[4] = std::log1p(chord); c[5] = std::log1p(dens); c[6] = std::log1p(densInst); c[7] = std::log1p(near);
        }
        // evidence.model.grid_features: the window's two strongest beat periods (comb filter over 72 periods).
        b.grid.assign(static_cast<size_t>(N * gridWidth), 0.0f);
        constexpr int periods = 72;
        std::array<float, periods> P {}, R {}, phase {};
        for (int i = 0; i < periods; ++i)
            P[static_cast<size_t>(i)] = static_cast<float>(std::exp(std::log(0.18) + (std::log(1.5) - std::log(0.18)) * i / (periods - 1)));
        for (int i = 0; i < periods; ++i)
        {
            float zr = 0, zi = 0;
            for (int q = 0; q < N; ++q)
            {
                const auto ang = 2.0f * static_cast<float>(M_PI) * b.onset[static_cast<size_t>(q)] / P[static_cast<size_t>(i)];
                zr += std::cos(ang);
                zi += std::sin(ang);
            }
            R[static_cast<size_t>(i)] = std::sqrt(zr * zr + zi * zi) / static_cast<float>(std::max(N, 1));
            phase[static_cast<size_t>(i)] = std::atan2(zi, zr);
        }
        auto Rm = R;
        int column = 0;
        for (int pass = 0; pass < 2; ++pass)
        {
            const auto kk = static_cast<int>(std::max_element(Rm.begin(), Rm.end()) - Rm.begin());
            const auto Pk = P[static_cast<size_t>(kk)];
            for (int q = 0; q < N; ++q)
            {
                const auto base = 2.0f * static_cast<float>(M_PI) * b.onset[static_cast<size_t>(q)] / Pk - phase[static_cast<size_t>(kk)];
                auto* g = &b.grid[static_cast<size_t>(q * gridWidth + column)];
                int k = 0;
                for (const int m : { 1, 2, 3, 4, 6, 8 })
                {
                    g[k++] = std::sin(static_cast<float>(m) * base);
                    g[k++] = std::cos(static_cast<float>(m) * base);
                }
                g[k++] = R[static_cast<size_t>(kk)];
                g[k++] = std::log(Pk);
            }
            column += 14;
            for (int i = 0; i < periods; ++i)
                if (std::abs(i - kk) <= 3) Rm[static_cast<size_t>(i)] = -1.0f;
        }
        out.push_back(std::move(b));
    }
    return out;
}

RepairEdits repairEdits(const std::vector<RepairNote>& k, const std::vector<RepairBatch>& batches, const std::vector<RepairOutput>& outputs)
{
    RepairEdits e;
    const auto nan = std::numeric_limits<double>::quiet_NaN();
    e.keep.assign(k.size(), nan);
    e.onset.assign(k.size(), nan);
    e.offset.assign(k.size(), nan);
    const auto& D = durations();
    for (size_t w = 0; w < batches.size(); ++w)
    {
        const auto& b = batches[w];
        const auto& o = outputs[w];
        for (int q = 0; q < b.count; ++q)
        {
            const auto i = static_cast<size_t>(b.first + q);
            const auto pk = sigmoid(o.keep[static_cast<size_t>(q)]);
            const auto donBin = boxArgmax(softmax(&o.onset[static_cast<size_t>(q * onsetBins)], onsetBins), 10);
            const auto ratioBin = boxArgmax(softmax(&o.ratio[static_cast<size_t>(q * ratioBins)], ratioBins), 3);
            const auto on = b.onset[static_cast<size_t>(q)], dur = b.duration[static_cast<size_t>(q)];
            const auto onK = on + (static_cast<float>(donBin) * 0.005f - 0.5f);
            const auto durK = std::max(dur, 1e-4f) * std::exp(static_cast<float>(ratioBin) * 0.05f - 4.0f);
            const auto ok = onK >= 0 && onK < static_cast<float>(repairWindow);
            e.keep[i] = ok ? pk : -1.0;
            e.onset[i] = static_cast<double>(onK + static_cast<float>(b.start));
            e.offset[i] = static_cast<double>((onK + durK) + static_cast<float>(b.start));
            for (int s = 0; s < insertSlots; ++s)
            {
                const auto* x = &o.insert[static_cast<size_t>((q * insertSlots + s) * insertWidth)];
                const auto pe = sigmoid(x[0]);
                const auto ip = static_cast<int>(std::max_element(x + 1, x + 50) - (x + 1)) - 24;
                const auto it = boxArgmax(softmax(x + 50, 401), 5);
                const auto pd = softmax(x + 451, 128);
                int idd = 0;
                float bestD = -1;
                for (int j = 0; j < 128; ++j)
                {
                    float v = 0;
                    for (int i2 = 0; i2 < 128; ++i2) v += pd[static_cast<size_t>(i2)] * D.agree[static_cast<size_t>(i2 * 128 + j)];
                    if (v > bestD) { bestD = v; idd = j; }
                }
                const auto onI = on + (static_cast<float>(it) * 0.01f - 1.0f);
                if (onI >= 0 && onI < static_cast<float>(repairWindow))
                    e.inserts.push_back({ static_cast<double>(onI) + b.start, static_cast<double>(onI + D.centre[static_cast<size_t>(idd)]) + b.start,
                                          std::clamp(static_cast<int>(b.pitch[static_cast<size_t>(q)]) + ip, 0, 127), static_cast<double>(pe) });
            }
        }
    }
    return e;
}

std::vector<Note> applyRepairs(const std::vector<RepairNote>& k, const RepairEdits& e, double keepTh, double insertTh)
{
    struct Row { double on, off; int pitch; float score; bool inserted; };
    std::vector<Row> rows;
    for (size_t j = 0; j < k.size(); ++j)
    {
        if (std::isnan(e.keep[j])) rows.push_back({ k[j].onset, k[j].offset, k[j].pitch, 1.0f, false });
        else if (e.keep[j] >= keepTh) rows.push_back({ e.onset[j], e.offset[j], k[j].pitch, static_cast<float>(e.keep[j]), false });
    }
    for (const auto& x : e.inserts)
        if (x.score >= insertTh) rows.push_back({ x.onset, x.offset, x.pitch, static_cast<float>(x.score), true });
    // _safe_dedup_idx: an insertion within 30 ms of a kept note of its pitch goes; insertions among themselves keep the
    // higher score.
    constexpr double tol = 0.03;
    std::map<int, std::vector<double>> keptOnsets;
    for (const auto& r : rows)
        if (!r.inserted) keptOnsets[r.pitch].push_back(r.on);
    for (auto& [p, v] : keptOnsets) std::sort(v.begin(), v.end());
    std::vector<size_t> inserts;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        if (!rows[i].inserted) continue;
        auto ok = true;
        if (const auto f = keptOnsets.find(rows[i].pitch); f != keptOnsets.end())
        {
            const auto& v = f->second;
            const auto at = static_cast<std::ptrdiff_t>(std::lower_bound(v.begin(), v.end(), rows[i].on) - v.begin());
            for (const auto r : { at - 1, at })
                if (r >= 0 && r < static_cast<std::ptrdiff_t>(v.size()) && std::abs(v[static_cast<size_t>(r)] - rows[i].on) < tol) ok = false;
        }
        if (ok) inserts.push_back(i);
    }
    std::vector<size_t> byKey(inserts);
    std::stable_sort(byKey.begin(), byKey.end(), [&](size_t a, size_t b)
                     { return std::tie(rows[a].pitch, rows[a].on) < std::tie(rows[b].pitch, rows[b].on); });
    std::vector<uint8_t> keep(byKey.size(), 1);
    for (size_t j = 0; j + 1 < byKey.size(); ++j)
    {
        const auto& a = rows[byKey[j]];
        const auto& b = rows[byKey[j + 1]];
        if (a.pitch != b.pitch || b.on - a.on >= tol || !keep[j]) continue;
        if (a.score >= b.score) keep[j + 1] = 0;
        else keep[j] = 0;
    }
    std::vector<size_t> chosen;
    for (size_t i = 0; i < rows.size(); ++i)
        if (!rows[i].inserted) chosen.push_back(i);
    for (size_t j = 0; j < byKey.size(); ++j)
        if (keep[j]) chosen.push_back(byKey[j]);
    std::sort(chosen.begin(), chosen.end());
    std::vector<Note> out;
    for (const auto i : chosen)
    {
        const auto& r = rows[i];
        out.push_back({ pythonRound(r.on, 4), pythonRound(std::max(r.off, r.on + 0.01), 4), r.pitch, r.score, r.inserted });
    }
    return out;
}

std::vector<DrumHit> decodeDrums(const std::vector<float>& onsetLogits, const std::vector<float>& velocityLogits, int frames, double threshold,
                                 int gap)
{
    const auto prob = [&](int t, int l) { return sigmoid(onsetLogits[static_cast<size_t>(t * drumKeys + l)]); };
    std::vector<int> last(drumKeys, -10);
    std::vector<DrumHit> hits;
    for (int t = 0; t < frames; ++t)
        for (int l = 0; l < drumKeys; ++l)
        {
            const auto v = prob(t, l);
            const auto left = prob(std::max(t - 1, 0), l), right = prob(std::min(t + 1, frames - 1), l);
            if (!(v >= static_cast<float>(threshold) && v >= left && v >= right) || t - last[static_cast<size_t>(l)] <= gap - 1) continue;
            last[static_cast<size_t>(l)] = t;
            const auto vel = static_cast<double>(sigmoid(velocityLogits[static_cast<size_t>(t * drumKeys + l)]));
            hits.push_back({ pythonRound(t / 50.0, 4), 27 + l, pythonRound(std::clamp(vel, 0.05, 1.0), 3) });
        }
    return hits;
}
}
