// D139: Clef's port of Dettato's front ends and decoders against Dettato 2.0.1 itself. Tests/Fixtures/dettato-parity.bin
// holds Dettato's outputs on synthetic inputs (Tools/dettato/make_fixtures.py); this file rebuilds the same inputs with
// the same integer recipes and compares. No weights, no network: the networks are replaced by the same fixed formulas.
#include "DettatoFrontEnd.h"
#include "DettatoGrouper.h"
#include "DettatoNotes.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <string>

using namespace composer::dettato;

namespace
{
struct Array
{
    std::vector<size_t> dims;
    std::vector<double> v;
    size_t rows() const { return dims.empty() ? 0 : dims[0]; }
    size_t cols() const { return dims.size() < 2 ? 1 : v.size() / std::max<size_t>(dims[0], 1); }
    double at(size_t r, size_t c) const { return v[r * cols() + c]; }
};

std::map<std::string, Array> readFixture(const char* path)
{
    std::map<std::string, Array> out;
    std::ifstream in(path, std::ios::binary);
    char magic[4] {};
    in.read(magic, 4);
    if (!in || std::memcmp(magic, "DTF1", 4) != 0) return out;
    const auto u32 = [&]
    {
        uint32_t x = 0;
        in.read(reinterpret_cast<char*>(&x), 4);
        return x;
    };
    while (in.peek() != EOF)
    {
        std::string name(u32(), '\0');
        in.read(name.data(), static_cast<std::streamsize>(name.size()));
        char kind = 0;
        in.read(&kind, 1);
        Array a;
        const auto rank = u32();
        size_t count = 1;
        for (uint32_t i = 0; i < rank; ++i) count *= a.dims.emplace_back(u32());
        a.v.resize(count);
        for (auto& x : a.v)
        {
            if (kind == 'f') { float f; in.read(reinterpret_cast<char*>(&f), 4); x = f; }
            else if (kind == 'd') in.read(reinterpret_cast<char*>(&x), 8);
            else { int64_t q; in.read(reinterpret_cast<char*>(&q), 8); x = static_cast<double>(q); }
        }
        out[name] = std::move(a);
    }
    return out;
}

int failures = 0;
void check(bool ok, const std::string& what, double detail = 0)
{
    std::printf("%s %s (%g)\n", ok ? "ok  " : "FAIL", what.c_str(), detail);
    failures += ok ? 0 : 1;
}

// ------------------------------------------------------------------------------- the recipes of make_fixtures.py
constexpr int tFrames = 1300;

std::vector<float> testAudio(int n, int sr, uint32_t seed = 12345)
{
    std::vector<float> x(static_cast<size_t>(n));
    auto v = seed;
    for (int i = 0; i < n; ++i)
    {
        v = v * 1664525u + 1013904223u;
        const auto noise = static_cast<double>(v >> 8) / 16777216.0 - 0.5;
        const auto t = static_cast<double>(i) / sr;
        x[static_cast<size_t>(i)] = static_cast<float>(
            0.25 * std::sin(2 * M_PI * 220.0 * t) + 0.15 * std::sin(2 * M_PI * 440.0 * t + 0.3)
            + 0.1 * std::sin(2 * M_PI * 659.25 * t) * (0.5 + 0.5 * std::sin(2 * M_PI * 0.5 * t)) + 0.08 * std::sin(2 * M_PI * 110.0 * t)
            + 0.02 * noise + 0.5 * std::exp(-std::fmod(t, 0.25) * 60.0) * noise);
    }
    return x;
}

std::vector<float> detunedAudio(int n, int sr)
{
    std::vector<float> x(static_cast<size_t>(n));
    const auto f = 220.0 * std::pow(2.0, 23.0 / 1200.0);
    const double parts[5][2] = { { 0.3, 1 }, { 0.15, 2 }, { 0.1, 3 }, { 0.2, 1.5 }, { 0.1, 3.0 * 1.25 } };
    for (int i = 0; i < n; ++i)
    {
        const auto t = static_cast<double>(i) / sr;
        double s = 0;
        for (const auto& p : parts) s += p[0] * std::sin(2 * M_PI * f * p[1] * t);
        x[static_cast<size_t>(i)] = static_cast<float>(s);
    }
    return x;
}

Maps testMaps()
{
    std::vector<std::vector<int64_t>> M(6, std::vector<int64_t>(static_cast<size_t>(tFrames * 88)));
    for (int h = 0; h < 6; ++h)
        for (uint64_t t = 0; t < tFrames; ++t)
            for (uint64_t k = 0; k < 88; ++k)
                M[static_cast<size_t>(h)][t * 88 + k] = static_cast<int64_t>(((t * 73856093ull) ^ (k * 19349663ull) ^ static_cast<uint64_t>((h + 1) * 83492791)) & 0xFFFFFFFFull) % 251;
    const auto raise = [&](int h, int t, int k, int64_t v) { auto& m = M[static_cast<size_t>(h)][static_cast<size_t>(t * 88 + k)]; m = std::max(m, v); };
    for (int i = 0;; ++i)
    {
        const auto s = 8 + 23 * i + (i * i * 7) % 11;
        if (s >= tFrames - 5) break;
        const auto key = (i * 29 + (i / 7) * 5) % 60 + 14, dur = 6 + (i * 13) % 45, h0 = i % 6 == 5 ? 3 : 0;
        for (int dt = -2; dt <= 2; ++dt)
            if (s + dt >= 0 && s + dt < tFrames) raise(h0, s + dt, key, 3900 - 1100 * std::abs(dt));
        for (int t = s; t < std::min(s + dur, tFrames); ++t) raise(h0 + 1, t, key, 3300 + (t * 7 + key) % 300);
        const auto e = s + dur;
        for (int dt = -2; dt <= 2; ++dt)
            if (e + dt >= 0 && e + dt < tFrames) raise(h0 + 2, e + dt, key, 3000 - 1000 * std::abs(dt));
        if (key + 12 < 88) raise(h0, s, key + 12, 1500);
    }
    Maps maps;
    maps.frames = tFrames;
    for (int h = 0; h < 6; ++h)
        for (const auto v : M[static_cast<size_t>(h)]) maps.heads[static_cast<size_t>(h)].push_back(static_cast<float>(static_cast<double>(v) / 4096.0));
    return maps;
}

std::vector<_Float16> testStates(bool stem)
{
    std::vector<_Float16> out(static_cast<size_t>(tFrames) * 88 * stateWidth);
    size_t i = 0;
    for (int64_t t = 0; t < tFrames; ++t)
        for (int64_t k = 0; k < 88; ++k)
            for (int64_t c = 0; c < stateWidth; ++c)
            {
                const auto v = stem ? (t * 61 + k * 43 + c * 29 + (t + k * c) % 89) % 251 - 125 : (t * 131 + k * 31 + c * 17 + (t * k + c) % 97) % 257 - 128;
                out[i++] = static_cast<_Float16>(static_cast<double>(v) / 64.0);
            }
    return out;
}

RepairOutput repairLogits(const RepairBatch& b)
{
    RepairOutput o;
    const auto f = [](double x) { return static_cast<float>(x); };
    for (int q = 0; q < b.count; ++q)
    {
        const auto p = b.pitch[static_cast<size_t>(q)];
        o.keep.push_back(f(static_cast<double>((q * 37 + p * 3) % 23 - 8) / 4.0));
        for (int j = 0; j < onsetBins; ++j) { const auto d = j - (100 + (q * 7 + p) % 21 - 10); o.onset.push_back(f(-static_cast<double>(d * d) / 40.0)); }
        for (int j = 0; j < ratioBins; ++j) { const auto d = j - (80 + (q * 5 + p) % 9 - 4); o.ratio.push_back(f(-static_cast<double>(d * d) / 10.0)); }
        for (int s = 0; s < insertSlots; ++s)
        {
            o.insert.push_back(f(static_cast<double>((q * 11 + s * 5 + p) % 13 - 9) / 2.0));
            for (int j = 0; j < 49; ++j) { const auto d = j - (24 + (q + s * 3) % 7 - 3); o.insert.push_back(f(-static_cast<double>(d * d) / 4.0)); }
            for (int j = 0; j < 401; ++j) { const auto d = j - (100 + (q * 3 + s) % 40); o.insert.push_back(f(-static_cast<double>(d * d) / 30.0)); }
            for (int j = 0; j < 128; ++j) { const auto d = j - (40 + (q + s) % 30); o.insert.push_back(f(-static_cast<double>(d * d) / 20.0)); }
        }
    }
    return o;
}

GroupOutput grouperOutputs(const GroupWindow& w)
{
    GroupOutput o;
    for (size_t r = 0; r < w.notes.size(); ++r)
    {
        const auto p = w.meta[r * 12 + 2];
        const auto band = static_cast<float>(p >= 48.0f) + static_cast<float>(p >= 72.0f);
        const auto pref = band == 0 ? 27 : band == 1 ? 0 : 30;
        for (int c = 0; c < instrumentCount; ++c)
            o.logits.push_back(static_cast<float>(c == pref) * 5.0f + 0.3f * std::sin(0.7f * static_cast<float>(c) + 0.05f * p));
        for (int d = 0; d < 32; ++d)
            o.embedding.push_back(std::cos(0.9f * static_cast<float>(d) + band * 2.1f) + 0.05f * std::sin(0.3f * static_cast<float>(d) + p * 0.1f));
        for (int d = 0; d < 176; ++d) o.state.push_back(std::sin(0.13f * static_cast<float>(d) * (band + 1) + 0.01f * p));
    }
    return o;
}

std::vector<LinearLayer> trackHead()
{
    const int dims[4] = { 182, 24, 24, 73 };
    std::vector<LinearLayer> layers;
    for (int li = 0; li < 3; ++li)
    {
        LinearLayer L { dims[li + 1], dims[li], {}, {} };
        for (int o = 0; o < L.out; ++o)
        {
            for (int i = 0; i < L.in; ++i) L.weights.push_back(static_cast<double>((o * 7 + i * 13 + li * 5) % 17 - 8) / 40.0);
            L.bias.push_back(static_cast<double>((o * 3 + li) % 5 - 2) / 10.0);
        }
        layers.push_back(std::move(L));
    }
    return layers;
}

double maxDiff(const std::vector<double>& a, const std::vector<double>& b)
{
    if (a.size() != b.size()) return INFINITY;
    double m = 0;
    for (size_t i = 0; i < a.size(); ++i) m = std::max(m, std::abs(a[i] - b[i]));
    return m;
}
}

int main()
{
    auto F = readFixture(CLEF_FIXTURE_DIR "/dettato-parity.bin");
    if (F.empty()) { std::printf("FAIL fixture missing\n"); return 1; }

    // ---------------------------------------------------------------------------------------------------- front ends
    const auto audio = testAudio(26 * 16000, 16000);
    {
        const auto X = harmonicSpectrum(audio.data(), 128000);
        const auto& frames = F["hcqt.frames"].v;
        std::vector<double> mine;
        for (int c = 0; c < channels; ++c)
            for (const auto t : frames)
                for (int b = 0; b < bins; ++b) mine.push_back(X[(static_cast<size_t>(c) * 800 + static_cast<size_t>(t)) * bins + static_cast<size_t>(b)]);
        const auto d = maxDiff(mine, F["hcqt"].v);
        check(d < 2e-3, "transcriber HCQT", d);
    }
    {
        std::vector<float> X, P;
        grouperFront(audio.data(), 64000, X, P);
        const auto& frames = F["front.frames"].v;
        std::vector<double> mx, mp;
        for (int c = 0; c < channels; ++c)
            for (const auto t : frames)
                for (int b = 0; b < bins; ++b) mx.push_back(X[(static_cast<size_t>(c) * 400 + static_cast<size_t>(t)) * bins + static_cast<size_t>(b)]);
        for (int b = 0; b < extendedBins; ++b)
            for (const auto t : frames) mp.push_back(P[static_cast<size_t>(b) * 400 + static_cast<size_t>(t)]);
        const auto dx = maxDiff(mx, F["front.X"].v);
        check(dx < 2e-3, "grouper front X (PCEN, standardised)", dx);
        double top = 0, worst = 0;
        for (size_t i = 0; i < mp.size(); ++i) top = std::max(top, std::abs(F["front.P"].v[i]));
        for (size_t i = 0; i < mp.size(); ++i) worst = std::max(worst, std::abs(mp[i] - F["front.P"].v[i]) / top);
        check(mp.size() == F["front.P"].v.size() && worst < 1e-4, "grouper front P (relative to its peak)", worst);
    }
    {
        const auto x44 = testAudio(static_cast<int>(1.5 * 44100), 44100, 777);
        std::vector<float> x16;
        for (const auto v : F["drums.audio16k"].v) x16.push_back(static_cast<float>(v));
        int frames = 0;
        const auto feats = drumFeatures(x44, x16, frames);
        std::vector<double> mine(feats.begin(), feats.end());
        const auto d = maxDiff(mine, F["drums.features"].v);
        check(static_cast<size_t>(frames) == F["drums.features"].rows() && d < 0.02, "drum features (float16)", d);
    }
    for (const auto& [name, input] : { std::pair { "tuning", detunedAudio(8 * 16000, 16000) },
                                      std::pair { "tuning.plain", std::vector<float>(audio.begin(), audio.begin() + 8 * 16000) } })
    {
        const auto t = estimateTuning(input);
        const auto& r = F[name].v;
        check(std::abs(t.cents - r[0]) < 0.05 && std::abs(t.strength - r[1]) < 1e-3 && std::abs(t.shift - r[2]) < 0.05
                  && std::abs(t.ratio - r[3]) < 1e-5,
              std::string(name) + " cents " + std::to_string(t.cents) + " vs " + std::to_string(r[0]), t.strength - r[1]);
    }

    // ---------------------------------------------------------------------------------------------------- drum peaks
    {
        std::vector<float> onset, velocity;
        for (int t = 0; t < 300; ++t)
            for (int k = 0; k < drumKeys; ++k)
            {
                onset.push_back(static_cast<float>(static_cast<double>((t * 17 + k * 5) % 41 - 30) / 4.0));
                velocity.push_back(static_cast<float>(static_cast<double>((t * 3 + k * 11) % 29 - 14) / 5.0));
            }
        const auto hits = decodeDrums(onset, velocity, 300, 0.5);
        const auto& r = F["drums.hits"];
        double d = hits.size() == r.rows() ? 0 : INFINITY;
        for (size_t i = 0; i < hits.size() && i < r.rows(); ++i)
            d = std::max({ d, std::abs(hits[i].onset - r.at(i, 0)), std::abs(hits[i].key - r.at(i, 1)), std::abs(hits[i].velocity - r.at(i, 2)) });
        check(d < 1e-3, "drum hits " + std::to_string(hits.size()), d);
    }

    // ---------------------------------------------------------------------------------------- notes, evidence, repair
    const auto maps = testMaps();
    const auto hiddenData = testStates(false), stemData = testStates(true);
    const States hidden { tFrames, hiddenData.data() }, stem { tFrames, stemData.data() };
    const Thresholds th;
    const auto raw = decodeNotes(maps, th);
    {
        const auto& r = F["notes"];
        double d = raw.size() == r.rows() ? 0 : INFINITY;
        for (size_t i = 0; i < raw.size() && i < r.rows(); ++i)
            d = std::max({ d, std::abs(raw[i].onset - r.at(i, 0)), std::abs(raw[i].offset - r.at(i, 1)), std::abs(raw[i].pitch - r.at(i, 2)),
                           std::abs(raw[i].confidence - r.at(i, 3)), std::abs(raw[i].slot - r.at(i, 4)) });
        check(d < 1e-9, "transcriber notes " + std::to_string(raw.size()), d);
    }
    const auto ev = evidence(maps, hidden, raw);
    {
        const auto& r = F["evidence"];
        int flips = 0;
        double worst = 0;
        for (size_t i = 0; i < r.v.size(); ++i)
        {
            const auto d = std::abs(ev[i] - r.v[i]);
            if (d > 1e-6) ++flips;
            if (i % evidenceWidth < 33 || d > 1.0 / 32 + 1e-6) worst = std::max(worst, d);
        }
        check(worst < 1e-3 && flips <= static_cast<int>(r.v.size() / 1000) + 2, "evidence (" + std::to_string(flips) + " int8 steps apart)", worst);
    }
    std::vector<int> order;
    const auto inputs = repairInputs(raw, order);
    {
        const auto& r = F["repair.inputs"];
        double d = inputs.size() == r.rows() ? 0 : INFINITY;
        for (size_t i = 0; i < inputs.size() && i < r.rows(); ++i)
            d = std::max({ d, std::abs(order[i] - F["repair.order"].v[i]), std::abs(inputs[i].pitch - r.at(i, 0)), std::abs(inputs[i].velocity - r.at(i, 1)),
                           std::abs(inputs[i].onset - r.at(i, 2)), std::abs(inputs[i].offset - r.at(i, 3)) });
        check(d == 0, "repairer inputs", d);
    }
    std::vector<float> sortedEvidence;
    for (const auto i : order) sortedEvidence.insert(sortedEvidence.end(), ev.begin() + static_cast<std::ptrdiff_t>(i) * evidenceWidth, ev.begin() + static_cast<std::ptrdiff_t>(i + 1) * evidenceWidth);
    const auto batches = repairBatches(inputs, sortedEvidence);
    {
        std::vector<double> ctx, grid;
        for (const auto& b : batches)
        {
            ctx.insert(ctx.end(), b.context.begin(), b.context.end());
            grid.insert(grid.end(), b.grid.begin(), b.grid.end());
        }
        const auto dc = maxDiff(ctx, F["repair.context"].v), dg = maxDiff(grid, F["repair.grid"].v);
        check(dc < 1e-4, "repairer context features", dc);
        check(dg < 1e-3, "repairer beat-grid features", dg);
    }
    std::vector<RepairOutput> outputs;
    for (const auto& b : batches) outputs.push_back(repairLogits(b));
    const auto edits = repairEdits(inputs, batches, outputs);
    {
        const auto& r = F["repair.edits"];
        double d = edits.keep.size() == r.rows() ? 0 : INFINITY;
        for (size_t i = 0; i < edits.keep.size() && i < r.rows(); ++i)
            for (const auto& [mine, col] : { std::pair { edits.keep[i], 0 }, std::pair { edits.onset[i], 1 }, std::pair { edits.offset[i], 2 } })
                if (!(std::isnan(mine) && std::isnan(r.at(i, static_cast<size_t>(col))))) d = std::max(d, std::abs(mine - r.at(i, static_cast<size_t>(col))));
        const auto& ri = F["repair.inserts"];
        double di = edits.inserts.size() == ri.rows() ? 0 : INFINITY;
        for (size_t i = 0; i < edits.inserts.size() && i < ri.rows(); ++i)
            di = std::max({ di, std::abs(edits.inserts[i].onset - ri.at(i, 0)), std::abs(edits.inserts[i].offset - ri.at(i, 1)),
                            std::abs(edits.inserts[i].pitch - ri.at(i, 2)), std::abs(edits.inserts[i].score - ri.at(i, 3)) });
        check(d < 1e-5, "repairer edits", d);
        check(di < 1e-5, "repairer insertions " + std::to_string(edits.inserts.size()), di);
    }
    const auto repaired = applyRepairs(inputs, edits, 0.4, 0.6);
    {
        const auto& r = F["repair.notes"];
        double d = repaired.size() == r.rows() ? 0 : INFINITY;
        for (size_t i = 0; i < repaired.size() && i < r.rows(); ++i)
            d = std::max({ d, std::abs(repaired[i].onset - r.at(i, 0)), std::abs(repaired[i].offset - r.at(i, 1)), std::abs(repaired[i].pitch - r.at(i, 2)),
                           std::abs(repaired[i].score - r.at(i, 3)) * 1e-2, std::abs(static_cast<double>(repaired[i].inserted) - r.at(i, 4)) });
        // Times are rounded to 0.1 ms; PyTorch's float32 exp can differ from Apple's by one ulp, which moves a time sitting
        // on a rounding boundary by one step (seen once in this fixture), so the times may differ by that one step.
        check(d < 1.1e-4, "repaired notes " + std::to_string(repaired.size()), d);
    }

    // ---------------------------------------------------------------------------------------------------- grouper
    const auto features = noteFeatures(repaired, maps, hidden, stem, th);
    {
        std::vector<double> meta(features.meta.begin(), features.meta.end());
        const auto dm = maxDiff(meta, F["group.meta"].v);
        check(dm < 1.1e-4, "grouper note scalars (times: one 0.1 ms rounding step)", dm);
        const auto& rt = F["group.taps"];
        double dt = 0;
        for (size_t i = 0; i < rt.v.size(); ++i) dt = std::max(dt, std::abs(static_cast<double>(features.taps[i]) - rt.v[i]) / (std::abs(rt.v[i]) + 1e-3));
        check(dt < 2e-3, "grouper taps (relative)", dt);
    }
    const auto windows = groupWindows(features, audio);
    {
        const auto& r = F["group.windows"];
        double d = windows.size() == r.rows() ? 0 : INFINITY;
        for (size_t i = 0; i < windows.size() && i < r.rows(); ++i)
        {
            const auto& w = windows[i];
            double sum = 0;
            for (const auto v : w.audio) sum += v;
            d = std::max({ d, std::abs(w.start - r.at(i, 0)), std::abs(static_cast<double>(w.notes.size()) - r.at(i, 1)), std::abs(w.notes.front() - r.at(i, 2)),
                           std::abs(w.notes.back() - r.at(i, 3)), std::abs(sum - r.at(i, 4)) * 1e-3, std::abs(w.audio[0] - r.at(i, 5)),
                           std::abs(w.audio[8000] - r.at(i, 6)), std::abs(w.audio[100000] - r.at(i, 7)), std::abs(w.audio[407999] - r.at(i, 8)) });
        }
        check(d < 1e-6, "grouper windows " + std::to_string(windows.size()), d);
    }
    std::vector<GroupOutput> groupOutputs;
    for (const auto& w : windows) groupOutputs.push_back(grouperOutputs(w));
    const auto tracks = groupTracks(features, windows, groupOutputs, trackHead(), 1.0);
    {
        const auto& r = F["group.tracks"];
        size_t row = 0;
        double d = 0;
        for (size_t ti = 0; ti < tracks.size(); ++ti)
            for (const auto& n : tracks[ti].notes)
            {
                if (row >= r.rows()) { d = INFINITY; break; }
                d = std::max({ d, std::abs(static_cast<double>(ti) - r.at(row, 0)), std::abs(tracks[ti].instrument - r.at(row, 1)), std::abs(n.onset - r.at(row, 2)),
                               std::abs(n.offset - r.at(row, 3)), std::abs(n.pitch - r.at(row, 4)), std::abs(n.velocity - r.at(row, 5)) });
                ++row;
            }
        check(row == r.rows() && d < 1.1e-4, "grouped tracks " + std::to_string(tracks.size()) + ", notes " + std::to_string(row), d);
    }
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
