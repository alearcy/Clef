#pragma once
// D146: the signal, the fixture and the measure that Tools/demucs/make_fixtures.py shares with the tests.
#include "Demucs.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <numbers>
#include <string>

namespace composer::demucs::parity
{
struct Array { std::vector<uint32_t> dims; std::vector<float> values; };

inline std::map<std::string, Array> read(const char* path)
{
    std::map<std::string, Array> result;
    std::ifstream in(path, std::ios::binary);
    const auto number = [&] { uint32_t x = 0; in.read(reinterpret_cast<char*>(&x), 4); return x; };
    char magic[4] {}, kind = 0;
    in.read(magic, 4);
    if (!in || std::memcmp(magic, "DTF1", 4) != 0) return result;
    while (in.peek() != EOF)
    {
        std::string name(number(), '\0');
        in.read(name.data(), static_cast<std::streamsize>(name.size()));
        in.read(&kind, 1);
        Array array;
        size_t count = 1;
        for (auto rank = number(); rank > 0; --rank) count *= array.dims.emplace_back(number());
        array.values.resize(count);
        in.read(reinterpret_cast<char*>(array.values.data()), static_cast<std::streamsize>(count * 4));
        if (!in || kind != 'f') return {};
        result[name] = std::move(array);
    }
    return result;
}

// [sides][n], make_fixtures.signal.
inline std::vector<float> signal(int n)
{
    using std::numbers::pi;
    std::vector<float> result(static_cast<size_t>(2 * n));
    uint32_t v = 2463534242u;
    for (int i = 0; i < n; ++i)
    {
        v = v * 1664525u + 1013904223u;
        const auto noise = (v >> 8) / 16777216.0 - 0.5;
        const auto t = i / 44100.0;
        const auto low = 0.2 * std::sin(2 * pi * 55.0 * t), drum = 0.6 * std::exp(-std::fmod(t, 0.5) * 40.0) * noise;
        result[static_cast<size_t>(i)] = static_cast<float>(low + drum + 0.15 * std::sin(2 * pi * 220.0 * t) + 0.05 * std::sin(2 * pi * 1760.0 * t + 0.3) + 0.01);
        result[static_cast<size_t>(n + i)] = static_cast<float>(low + drum + 0.12 * std::sin(2 * pi * 329.63 * t) * (0.5 + 0.5 * std::sin(2 * pi * 0.5 * t)) + 0.01);
    }
    return result;
}

// The signal through separate(), every `step`th sample of each stem: [source][side][...].
inline std::vector<float> separated(const Model& model, int length, int step)
{
    const auto x = signal(length);
    std::vector<std::vector<float>> lanes(sourceCount * sides);
    separate(model, length,
             [&](int64_t from, int count, float* left, float* right)
             {
                 std::copy_n(x.begin() + from, count, left);
                 std::copy_n(x.begin() + length + from, count, right);
             },
             [&](int64_t from, int count, const float* const* stems)
             {
                 for (auto at = (from + step - 1) / step * step; at < from + count; at += step)
                     for (size_t lane = 0; lane < lanes.size(); ++lane) lanes[lane].push_back(stems[lane][at - from]);
             },
             [](float) { return true; });
    std::vector<float> result;
    for (const auto& lane : lanes) result.insert(result.end(), lane.begin(), lane.end());
    return result;
}

inline double errorDb(const std::vector<float>& got, const std::vector<float>& want)
{
    if (got.size() != want.size() || want.empty()) return 999;
    double error = 0, power = 0;
    for (size_t i = 0; i < want.size(); ++i)
    {
        error += (static_cast<double>(got[i]) - want[i]) * (static_cast<double>(got[i]) - want[i]);
        power += static_cast<double>(want[i]) * want[i];
    }
    return 10.0 * std::log10(std::max(error, 1.0e-30) / power);
}
}
