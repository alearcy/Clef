// D139: the built-in equalizer's DSP (Source/BuiltinEqDsp.h): matched-magnitude accuracy, no cramping
// near Nyquist, cut slopes, auto gain, bit-exact bypass, stability and the dynamic band.
#include "BuiltinEqDsp.h"
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace composer::eq;

namespace
{
void require(bool condition, const std::string& message)
{
    if (!condition) throw std::runtime_error(message);
}

double analogDb(const BandSettings& band, double hz)
{
    const auto sections = sectionsFor(band);
    double total = 0.0;
    for (int i = 0; i < sections; ++i)
        total += 10.0 * std::log10(prototype(band.type, band.gainDb, band.q, sections, i).magnitudeSquared(hz / band.frequency));
    return total;
}

BandSettings band(BandType type, double hz, double gain, double q, int slope = 12)
{
    BandSettings b;
    b.enabled = true;
    b.type = type;
    b.frequency = hz;
    b.gainDb = gain;
    b.q = q;
    b.slope = slope;
    return b;
}

// Measured steady-state gain of the processor at hz, in dB.
double measuredDb(Processor& p, double rate, double hz)
{
    p.reset();
    const int n = static_cast<int>(rate); // one second: the glides and the filters settle
    std::vector<double> left(static_cast<size_t>(n)), right(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) left[static_cast<size_t>(i)] = right[static_cast<size_t>(i)] = std::sin(2.0 * pi * hz * i / rate);
    double* data[] { left.data(), right.data() };
    p.process(data, 2, n);
    double peak = 0.0;
    for (int i = n / 2; i < n; ++i) peak = std::max(peak, std::abs(left[static_cast<size_t>(i)]));
    return 20.0 * std::log10(peak);
}

void accuracy()
{
    const double rate = 44100.0;
    const std::vector<BandSettings> bands { band(BandType::bell, 1000, 6, 1), band(BandType::bell, 16000, 9, 2), band(BandType::bell, 200, -12, 4),
                                            band(BandType::lowShelf, 150, 6, 0.7071), band(BandType::highShelf, 8000, -6, 0.7071),
                                            band(BandType::highShelf, 15000, 8, 0.7071), band(BandType::lowCut, 80, 0, 0.7071),
                                            band(BandType::highCut, 12000, 0, 0.7071) };
    for (const auto& b : bands)
        for (double hz = 20.0; hz < 20000.0; hz *= 1.12)
        {
            const auto digital = bandResponseDb(b, b.gainDb, rate, hz), analog = analogDb(b, hz);
            // Matched design: a band below fs/8 follows the analog curve within 0.05 dB; any band stays
            // within 1.2 dB of it up to 20 kHz (the bilinear transform is off by several dB there).
            const auto tolerance = b.frequency < rate / 8 ? 0.05 : 1.2;
            if (analog > -40.0)
                require(std::abs(digital - analog) < tolerance, "Band type " + std::to_string(static_cast<int>(b.type)) + " at " + std::to_string(b.frequency)
                        + " Hz deviates at " + std::to_string(hz) + " Hz: " + std::to_string(digital) + " vs " + std::to_string(analog));
        }
    // The peak of a 9 dB bell at 16 kHz stays at 9 dB (the bilinear transform would cramp and shift it).
    require(std::abs(bandResponseDb(bands[1], 9, rate, 16000) - 9.0) < 0.1, "16 kHz bell keeps its peak gain");
}

void slopes()
{
    const double rate = 48000.0;
    for (int slope : cutSlopes)
    {
        const auto b = band(BandType::highCut, 1000, 0, 0.7071, slope);
        const auto at = bandResponseDb(b, 0, rate, 1000), octave = bandResponseDb(b, 0, rate, 4000) - bandResponseDb(b, 0, rate, 8000);
        require(std::abs(at + 3.01) < 0.2, "Butterworth cut is -3 dB at its frequency (slope " + std::to_string(slope) + ")");
        require(std::abs(octave - slope) < 1.0, "Cut falls " + std::to_string(slope) + " dB per octave, measured " + std::to_string(octave));
    }
    const auto notch = band(BandType::notch, 1000, 0, 4);
    require(bandResponseDb(notch, 0, rate, 1000) < -60.0, "Notch is deep at its frequency");
}

void processing()
{
    const double rate = 48000.0;
    Processor p;
    p.prepare(rate);
    // Bypass: no band enabled, no output gain: bit-exact.
    std::vector<float> l(4096), r(4096), lc, rc;
    for (size_t i = 0; i < l.size(); ++i) l[i] = r[i] = static_cast<float>(std::sin(i * 0.01) * 0.5 + std::sin(i * 0.37) * 0.25);
    lc = l; rc = r;
    float* fd[] { l.data(), r.data() };
    p.process(fd, 2, static_cast<int>(l.size()));
    require(l == lc && r == rc, "All bands off is bit-exact");

    p.settings[0] = band(BandType::bell, 2000, 6, 1);
    require(std::abs(measuredDb(p, rate, 2000) - 6.0) < 0.1, "Processor applies the bell gain");
    require(std::abs(measuredDb(p, rate, 100) - 0.0) < 0.1, "Processor leaves distant frequencies alone");

    // Auto gain: a broad +6 dB shelf is compensated so the mean level stays put.
    Processor a;
    a.prepare(rate);
    a.settings[0] = band(BandType::highShelf, 1000, 6, 0.7071);
    a.autoGain = true;
    require(a.outputGainDb() < -2.0, "Auto gain lowers the output for a boost");
    std::array<BandSettings, maximumBands> curve = a.settings;
    double mean = 0.0;
    for (int k = 0; k < 64; ++k) { const auto hz = 20.0 * std::pow(1000.0, (k + 0.5) / 64); for (const auto& b : curve) mean += bandResponseDb(b, b.gainDb, rate, hz); }
    require(std::abs(mean / 64 + a.outputGainDb()) < 1e-6, "Auto gain cancels the curve's mean");
}

void stability()
{
    const double rate = 44100.0;
    Processor p;
    p.prepare(rate);
    p.settings[0] = band(BandType::bell, 20, 30, 40);
    p.settings[1] = band(BandType::highShelf, 22000, -30, 0.1);
    p.settings[2] = band(BandType::lowCut, 10, 0, 40, 48);
    p.settings[3] = band(BandType::highCut, 30000, 0, 0.1, 48);
    p.settings[4] = band(BandType::notch, 19000, 0, 40);
    p.reset();
    std::vector<double> x(44100, 0.0), y(44100, 0.0);
    x[0] = 1.0;
    double* d[] { x.data(), y.data() };
    // Sweep the bell while processing: the coefficients change every 16 samples.
    for (int block = 0; block < 44100 / 512; ++block)
    {
        p.settings[0].frequency = 20.0 * std::pow(1000.0, block / 86.0);
        p.process(d, 2, 512);
        for (int i = 0; i < 512; ++i) { d[0]++; d[1]++; }
    }
    for (auto v : x) require(std::isfinite(v) && std::abs(v) < 1e6, "Extreme settings stay finite");
}

void dynamicBand()
{
    const double rate = 48000.0;
    Processor p;
    p.prepare(rate);
    auto b = band(BandType::bell, 1000, 0, 1);
    b.dynamic = true;
    b.thresholdDb = -30.0;
    b.rangeDb = -6.0;
    b.attackMs = 5;
    b.releaseMs = 50;
    p.settings[0] = b;
    // A loud tone at the band drives it to its full range; a quiet one leaves it alone.
    require(std::abs(measuredDb(p, rate, 1000) - (-6.0)) < 0.3, "Loud signal pulls a dynamic band to its range");
    p.reset();
    std::vector<double> l(48000), r(48000);
    for (size_t i = 0; i < l.size(); ++i) l[i] = r[i] = 0.001 * std::sin(2 * pi * 1000 * i / rate);
    double* d[] { l.data(), r.data() };
    p.process(d, 2, 48000);
    require(std::abs(p.dynamicOffsetDb(0)) < 0.01, "Quiet signal leaves the dynamic band at its static gain");
    // Upward range.
    p.settings[0].rangeDb = 4.0;
    require(std::abs(measuredDb(p, rate, 1000) - 4.0) < 0.3, "Positive range expands upward");
}
}

int main()
{
    try
    {
        accuracy();
        slopes();
        processing();
        stability();
        dynamicBand();
    }
    catch (const std::exception& e)
    {
        std::cerr << "FAIL: " << e.what() << "\n";
        return 1;
    }
    std::cout << "BuiltinEq tests passed\n";
    return 0;
}
