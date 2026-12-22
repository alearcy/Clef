// D140: the built-in compressor's DSP (Source/BuiltinCompressorDsp.h): static curve and knee, attack and
// release timing, automatic make-up, dry mix, external key and stability.
#include "BuiltinCompressorDsp.h"
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace composer::compressor;

namespace
{
void require(bool condition, const std::string& message)
{
    if (!condition) throw std::runtime_error(message);
}
bool near(double a, double b, double tolerance) { return std::abs(a - b) <= tolerance; }

void staticCurve()
{
    // Hard knee: 4:1 above -20 dB.
    require(near(gainComputerDb(-30, -20, 4, 0), 0.0, 1e-12), "Below threshold: no gain change");
    require(near(gainComputerDb(-10, -20, 4, 0), -7.5, 1e-12), "10 dB over at 4:1 loses 7.5 dB");
    // Soft knee: continuous at both knee edges and halfway inside it.
    require(near(gainComputerDb(-23, -20, 4, 6), 0.0, 1e-12), "Knee starts at threshold - knee/2");
    require(near(gainComputerDb(-17, -20, 4, 6), -2.25, 1e-12), "Knee ends on the straight line");
    require(gainComputerDb(-20, -20, 4, 6) < 0.0 && gainComputerDb(-20, -20, 4, 6) > -0.75, "Knee is soft at the threshold");
    require(near(gainComputerDb(0, -20, 1, 6), 0.0, 1e-12), "1:1 never compresses");
}

// Runs a constant-level square-ish DC signal and returns the gain reduction trajectory.
std::vector<double> step(Processor& p, double rate, double level, int samples)
{
    std::vector<double> l(static_cast<size_t>(samples), level), r(static_cast<size_t>(samples), level), reduction;
    reduction.reserve(static_cast<size_t>(samples));
    for (int i = 0; i < samples; ++i)
    {
        double* d[] { &l[static_cast<size_t>(i)], &r[static_cast<size_t>(i)] };
        p.process(d, 2, 1);
        reduction.push_back(p.currentReductionDb());
    }
    (void) rate;
    return reduction;
}

void timing()
{
    const double rate = 48000.0;
    Processor p;
    p.settings = { -20, 4, 0, 10, 100, 0, 1, false, 0 };
    p.prepare(rate);
    // 0 dBFS: the target reduction is -15 dB; after one attack time constant 63 % of it is reached.
    auto r = step(p, rate, 1.0, 48000);
    const auto at = r[static_cast<size_t>(rate * 0.010)];
    require(near(at, -15.0 * (1 - std::exp(-1.0)), 0.2), "Attack time constant, measured " + std::to_string(at));
    require(near(r.back(), -15.0, 1e-3), "Settles on the static curve");
    // Silence: release back toward 0 dB with its own time constant.
    auto back = step(p, rate, 0.0, 48000);
    const auto rel = back[static_cast<size_t>(rate * 0.100)];
    require(near(rel, -15.0 * std::exp(-1.0), 0.3), "Release time constant, measured " + std::to_string(rel));
    // Independence from the sample rate.
    Processor q;
    q.settings = p.settings;
    q.prepare(96000.0);
    auto r96 = step(q, 96000.0, 1.0, 96000);
    require(near(r96[960], at, 0.2), "Attack does not depend on the sample rate");
}

void makeupAndMix()
{
    Settings s { -20, 4, 0, 10, 100, 0, 1, true, 0 };
    require(near(autoMakeupDb(s), 7.5, 1e-12), "Auto make-up gives back half the reduction at 0 dBFS");
    // Mix 0 is the dry signal, bit for bit.
    Processor p;
    p.settings = { -40, 20, 0, 0.1, 10, 12, 0.0, true, 0 };
    p.prepare(48000.0);
    std::vector<float> l(4800), r(4800);
    for (size_t i = 0; i < l.size(); ++i) l[i] = r[i] = static_cast<float>(0.8 * std::sin(0.05 * static_cast<double>(i)));
    const auto dl = l, dr = r;
    float* d[] { l.data(), r.data() };
    p.process(d, 2, static_cast<int>(l.size()));
    require(l == dl && r == dr, "Mix 0 is dry");
}

void externalKey()
{
    const double rate = 48000.0;
    Processor p;
    p.settings = { -20, 10, 0, 1, 50, 0, 1, false, 0 };
    p.prepare(rate);
    // A quiet signal keyed by a loud sidechain is turned down; without the key it is not.
    std::vector<double> l(4800, 0.01), r(4800, 0.01), kl(4800, 1.0), kr(4800, 1.0);
    double* d[] { l.data(), r.data() };
    const double* k[] { kl.data(), kr.data() };
    p.process(d, 2, 4800, k, 2);
    require(l.back() < 0.01 * 0.2, "External key drives the reduction");
    Processor q;
    q.settings = p.settings;
    q.prepare(rate);
    std::vector<double> m(4800, 0.01), n(4800, 0.01);
    double* e[] { m.data(), n.data() };
    q.process(e, 2, 4800);
    require(near(m.back(), 0.01, 1e-9), "Quiet signal alone is untouched");
}

void sidechainFilter()
{
    const double rate = 48000.0;
    Processor p;
    p.settings = { -30, 10, 0, 1, 50, 0, 1, false, 200 };
    p.prepare(rate);
    // 40 Hz at -6 dBFS barely reaches the detector through a 200 Hz high-pass (-28 dB): little reduction.
    std::vector<double> l(48000), r(48000);
    for (size_t i = 0; i < l.size(); ++i) l[i] = r[i] = 0.5 * std::sin(2 * composer::eq::pi * 40 * static_cast<double>(i) / rate);
    double* d[] { l.data(), r.data() };
    p.process(d, 2, 48000);
    const auto filtered = p.takeReduction();
    Processor q;
    q.settings = p.settings;
    q.settings.sidechainHighPassHz = 0;
    q.prepare(rate);
    for (size_t i = 0; i < l.size(); ++i) l[i] = r[i] = 0.5 * std::sin(2 * composer::eq::pi * 40 * static_cast<double>(i) / rate);
    q.process(d, 2, 48000);
    const auto plain = q.takeReduction();
    require(filtered > plain + 10.0, "Sidechain high-pass ignores the low end: " + std::to_string(filtered) + " vs " + std::to_string(plain));
}

void stability()
{
    Processor p;
    p.settings = { -60, 100, 24, 0.01, 1, 30, 1, true, 500 };
    p.prepare(44100.0);
    std::vector<float> l(44100), r(44100);
    for (size_t i = 0; i < l.size(); ++i) l[i] = r[i] = (i % 2 == 0 ? 1.0f : -1.0f) * static_cast<float>(i % 100) / 50.0f;
    l[100] = 1e30f;
    float* d[] { l.data(), r.data() };
    p.process(d, 2, 44100);
    for (size_t i = 200; i < l.size(); ++i) require(std::isfinite(l[i]), "Extreme settings stay finite");
}
}

int main()
{
    try
    {
        staticCurve();
        timing();
        makeupAndMix();
        externalKey();
        sidechainFilter();
        stability();
    }
    catch (const std::exception& e)
    {
        std::cerr << "FAIL: " << e.what() << "\n";
        return 1;
    }
    std::cout << "BuiltinCompressor tests passed\n";
    return 0;
}
