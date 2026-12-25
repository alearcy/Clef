// D146: Clef's port of Demucs's framing against Demucs 4.1.0 itself. Tests/Fixtures/demucs-parity.bin holds Demucs's
// outputs on a synthetic signal (Tools/demucs/make_fixtures.py), which DemucsParity.h rebuilds. No weights: the network
// is replaced by the same formula on both sides.
#include "DemucsParity.h"
#include <cstdio>

using namespace composer::demucs;

namespace
{
int failures = 0;
void check(bool passed, const char* what, double value)
{
    std::printf("%s %s (%.1f dB)\n", passed ? "PASS" : "FAIL", what, value);
    if (!passed) ++failures;
}
}

int main()
{
    const auto fixture = parity::read(CLEF_FIXTURE_DIR "/demucs-parity.bin");
    if (fixture.size() != 6) { std::printf("FAIL the fixture\n"); return 1; }
    Spectrum spectrum;
    const auto signal = parity::signal(window);
    std::vector<float> spec(static_cast<size_t>(2 * sides) * bins * frames), back(static_cast<size_t>(sides) * window);
    spectrum.forward(signal.data(), spec.data());
    std::vector<float> got;
    for (size_t i = 0; i < spec.size(); i += 997) got.push_back(spec[i]);
    auto error = parity::errorDb(got, fixture.at("spec").values);
    check(error < -100, "the spectrogram", error);

    for (size_t channel = 0; channel < 4; ++channel)
        for (size_t bin = 0; bin < bins; ++bin)
            for (size_t frame = 0; frame < frames; ++frame)
                spec[(channel * bins + bin) * frames + frame] *= static_cast<float>(bin % 7 + 1) / 8.0f;
    spectrum.inverse(spec.data(), back.data());
    got.clear();
    for (size_t side = 0; side < sides; ++side)
        for (size_t i = 0; i < window; i += 101) got.push_back(back[side * window + i]);
    error = parity::errorDb(got, fixture.at("inverse").values);
    check(error < -100, "the inverse", error);

    const Model stand = [](const std::vector<float>& mix, std::vector<float>& stems)
    {
        stems.resize(sourceCount * mix.size());
        for (size_t source = 0; source < sourceCount; ++source)
            for (size_t i = 0; i < mix.size(); ++i)
                stems[source * mix.size() + i] = mix[i] * static_cast<float>(source + 1) / 7.0f
                    * (0.5f + 0.5f * static_cast<float>(i % window) / static_cast<float>(window));
    };
    const std::pair<const char*, int> lengths[] { { "overlap", 700001 }, { "short", 100000 }, { "exact", stride * 2 } };
    for (const auto& [name, length] : lengths)
    {
        error = parity::errorDb(parity::separated(stand, length, 501), fixture.at(name).values);
        check(error < -100, name, error);
    }
    check(!separate(stand, stride * 2, [](int64_t, int count, float* l, float* r) { std::fill_n(l, count, 0.f); std::fill_n(r, count, 0.f); },
                    [](int64_t, int, const float* const*) {}, [](float done) { return done < 0.4f; }), "stopping", 0);

    // Down and up again keeps a tone in the band; the same outputs come from any starting point.
    const Resampler down(48000, sampleRate), up(sampleRate, 48000);
    const int n = 48000;
    const auto run = [](const Resampler& r, const std::vector<float>& x, int64_t first, int count)
    {
        const auto range = r.needed(first, count);
        std::vector<float> in(static_cast<size_t>(range.end - range.begin)), out(static_cast<size_t>(count));
        for (auto i = std::max<int64_t>(0, range.begin); i < std::min<int64_t>(range.end, static_cast<int64_t>(x.size())); ++i)
            in[static_cast<size_t>(i - range.begin)] = x[static_cast<size_t>(i)];
        r.process(in.data(), first, count, out.data());
        return out;
    };
    std::vector<float> tone(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) tone[static_cast<size_t>(i)] = static_cast<float>(std::sin(0.4 * i) * std::sin(std::numbers::pi * i / n));
    const auto low = run(down, tone, 0, static_cast<int>(down.outputs(n)));
    const auto again = run(up, low, 0, n);
    error = parity::errorDb(again, tone);
    check(error < -70, "resampling down and up", error);
    const auto part = run(up, low, 12345, 1000);
    check(std::equal(part.begin(), part.end(), again.begin() + 12345), "resampling from the middle", 0);
    return failures == 0 ? 0 : 1;
}
