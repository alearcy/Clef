#pragma once
#include <cstdint>
#include <array>
#include <type_traits>
#include <cmath>
#include <optional>
#include <atomic>

namespace composer::midi
{
inline constexpr int eventCapacity = 4096;
// The application owns one active document; any graph encountering an opaque MIDI boundary
// reports here for its message-thread session to stop and display the retained-data error.
inline std::atomic<bool> opaqueMidiEncountered { false };
// Value-only provenance: no snapshot pointer or MPE identity is owned by an event.
struct AttackContext
{
    enum class Position { unbound, editSeconds, editBeats };
    std::uint64_t part = 0, target = 0, epoch = 0;
    // Unbound while constructing from a sequence; its owning source node publishes edit units.
    double sourceTime = 0.0, generatedBeat = 0.0;
    bool directed = false, generated = false;
    Position position = Position::unbound;
    std::uint64_t routedTarget = 0;
    int routedRow = -1;
    bool live = false; // D38: played now on a monitored input, so it never waits for the parts' delay

    bool isDirected() const noexcept { return directed && part != 0 && target != 0 && epoch != 0; }
};
static_assert(std::is_trivially_copyable_v<AttackContext>);

// FIFO ownership follows each source part's MIDI stream; generated releases retain exact attacks.
class Routes
{
public:
    static constexpr size_t capacity = 512;
    struct Route { AttackContext context; int key = 0, value = -1; std::int64_t due = 0; std::uint64_t order = 0; std::uint32_t source = 0; bool queued = false; std::int64_t advance = 0; };
    bool add(AttackContext context, int key, int value, std::int64_t due = 0, std::uint32_t source = 0, std::int64_t advance = 0) noexcept
    {
        for (auto& route : routes)
            if (route.order == 0) { route = { context, key, value, due, ++serial, source, false, advance }; return true; }
        return false;
    }
    std::optional<Route> take(const AttackContext& context, int key, bool deferRemoval = false, bool exactAttack = false) noexcept
    {
        Route* found = nullptr;
        for (auto& route : routes)
            if (route.order != 0 && !route.queued && route.key == key && route.context.part == context.part
                && (!exactAttack || (route.context.sourceTime == context.sourceTime && route.context.position == context.position))
                && (!context.generated || (route.context.generated && route.context.generatedBeat == context.generatedBeat))
                && (found == nullptr || route.order < found->order)) found = &route;
        if (found == nullptr) return {};
        auto result = *found;
        if (deferRemoval) found->queued = true; else found->order = 0;
        return result;
    }
    void erase(std::uint64_t order) noexcept { for (auto& route : routes) if (route.order == order) route.order = 0; }
    bool empty() const noexcept { for (const auto& route : routes) if (route.order != 0) return false; return true; }
    const Route* findAttack(const AttackContext& context, int key) const noexcept
    {
        for (const auto& route : routes)
            if (route.order != 0 && route.key == key && route.context.part == context.part
                && route.context.sourceTime == context.sourceTime && route.context.position == context.position) return &route;
        return nullptr;
    }
    bool hasAttack(const AttackContext& context, int key) const noexcept { return findAttack(context, key) != nullptr; }
    void retainStarted(std::int64_t now) noexcept
    { for (auto& route : routes) if (route.order != 0) { if (route.due >= now) route.order = 0; else route.queued = false; } }
    template <typename Callback> void drain(Callback&& callback) noexcept
    { for (auto& route : routes) if (route.order != 0 && callback(route)) route.order = 0; }
    template <typename Callback> void clear(Callback&& callback) noexcept
    {
        for (auto& route : routes) if (route.order != 0) { callback(route); route.order = 0; }
    }
    void clear() noexcept { clear([](const Route&) {}); }
private:
    std::array<Route, capacity> routes {};
    std::uint64_t serial = 0;
};

// One merged generator key may have directed and ordinary contributors; no extra voices.
class Contributions
{
public:
    static constexpr size_t capacity = 256;
    bool press(int key, std::uint32_t source, AttackContext context) noexcept
    {
        Entry* free = nullptr;
        for (auto& entry : entries)
        {
            if (entry.count == 0) { if (free == nullptr) free = &entry; continue; }
            if (entry.key != key) continue;
            if (context.isDirected() && entry.context.isDirected()
                && (context.target != entry.context.target || context.epoch != entry.context.epoch)) return false;
            if (entry.source == source)
            {
                if (entry.count == UINT16_MAX) return false;
                ++entry.count;
                if (context.isDirected()) entry.context = context;
                return true;
            }
        }
        if (free == nullptr) return false;
        *free = { key, source, context, 1 };
        return true;
    }
    void release(int key, std::uint32_t source) noexcept
    {
        for (auto& entry : entries)
            if (entry.count != 0 && entry.key == key && entry.source == source) { --entry.count; return; }
    }
    bool contains(int key) const noexcept
    {
        for (const auto& entry : entries) if (entry.count != 0 && entry.key == key) return true;
        return false;
    }
    AttackContext contextFor(int key) const noexcept
    {
        AttackContext result;
        for (const auto& entry : entries)
            if (entry.count != 0 && entry.key == key)
            {
                result = entry.context;
                if (result.isDirected()) break;
            }
        return result;
    }
    void erase(int key) noexcept { for (auto& entry : entries) if (entry.key == key) entry.count = 0; }
    int eraseDirected() noexcept
    {
        int removed = 0;
        for (auto& entry : entries) if (entry.count != 0 && entry.context.isDirected()) { removed += entry.count; entry.count = 0; }
        return removed;
    }
    void clear() noexcept { for (auto& entry : entries) entry.count = 0; }
private:
    struct Entry { int key = 0; std::uint32_t source = 0; AttackContext context; std::uint16_t count = 0; };
    std::array<Entry, capacity> entries {};
};
}
