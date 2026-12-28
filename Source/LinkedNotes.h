#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <memory>
#include <vector>

// D151: who holds each note of an instrument played by several tracks. A pitch, a sustain or a sostenuto pedal held
// by two tracks on one channel ends when the last of them lets go. Source 0 is the instrument track itself (any ID
// that is not a linked track's). Built on the message thread; everything else runs on the audio thread and allocates
// nothing.
namespace composer::linkedTrack
{
class HeldNotes
{
public:
    static constexpr int notes = 16 * 128, pedals = 16 * 2;

    // `previous` belongs to the graph this one replaces: what it holds is taken over at the first block.
    HeldNotes(const std::vector<std::uint32_t>& linked, std::shared_ptr<HeldNotes> previous) : before(std::move(previous))
    {
        sources.reserve(linked.size() + 1);
        sources.push_back({});
        for (const auto id : linked) sources.push_back({ id, {} });
        // A chain of graphs that never played would otherwise keep every state alive.
        if (before != nullptr && before->settled.load(std::memory_order_acquire)) before->before.reset();
    }

    // Takes over the notes of the replaced graph; those of a track no longer linked are released.
    template <typename Release> void settle(Release&& release)
    {
        if (settled.load(std::memory_order_relaxed)) return;
        if (before != nullptr)
        {
            before->settle(release);
            for (auto& old : before->sources)
                if (auto* now = find(old.id)) now->held = old.held;
            for (auto& old : before->sources)
                if (find(old.id) == nullptr)
                {
                    eachHeld(old, [&](int key) { if (!heldByAny(key, nullptr)) release(key); });
                    old.held = {};
                }
        }
        settled.store(true, std::memory_order_release);
    }

    bool isSettled() const { return settled.load(std::memory_order_acquire); }
    void press(std::uint32_t id, int key) { set(source(id), key, true); }
    // Whether the release reaches the instrument.
    bool lift(std::uint32_t id, int key)
    {
        auto& from = source(id);
        set(from, key, false);
        return !heldByAny(key, &from);
    }
    // Everything one source holds on a channel (0-based): `release` gets what nobody else holds. True when no other
    // source holds a note there, so a message about the whole channel may pass.
    template <typename Release> bool liftChannel(std::uint32_t id, int channel, Release&& release)
    {
        auto& from = source(id);
        bool alone = true;
        for (int key = channel * 128; key < (channel + 1) * 128; ++key)
        {
            const bool elsewhere = heldByAny(key, &from);
            alone = alone && !elsewhere;
            if (!holds(from, key)) continue;
            set(from, key, false);
            if (!elsewhere) release(key);
        }
        return alone;
    }
    void clear() { for (auto& s : sources) s.held = {}; }

    static int noteKey(int channel, int pitch) { return (channel - 1) * 128 + pitch; }
    static int pedalKey(int channel, bool sostenuto) { return notes + (channel - 1) * 2 + (sostenuto ? 1 : 0); }

private:
    struct Source { std::uint32_t id = 0; std::array<std::uint64_t, (notes + pedals + 63) / 64> held {}; };
    Source* find(std::uint32_t id)
    {
        for (auto& s : sources) if (s.id == id) return &s;
        return nullptr;
    }
    Source& source(std::uint32_t id) { auto* found = find(id); return found != nullptr ? *found : sources.front(); }
    static bool holds(const Source& s, int key) { return (s.held[static_cast<size_t>(key / 64)] >> (key % 64) & 1u) != 0; }
    static void set(Source& s, int key, bool on)
    {
        const auto bit = std::uint64_t { 1 } << (key % 64);
        auto& word = s.held[static_cast<size_t>(key / 64)];
        word = on ? word | bit : word & ~bit;
    }
    bool heldByAny(int key, const Source* except) const
    {
        return std::any_of(sources.begin(), sources.end(), [&](const Source& s) { return &s != except && holds(s, key); });
    }
    template <typename Visit> static void eachHeld(const Source& s, Visit&& visit)
    {
        for (size_t w = 0; w < s.held.size(); ++w)
            for (auto word = s.held[w]; word != 0; word &= word - 1) visit(static_cast<int>(w * 64) + std::countr_zero(word));
    }
    std::vector<Source> sources;
    std::shared_ptr<HeldNotes> before;
    std::atomic<bool> settled { false };
};
}
