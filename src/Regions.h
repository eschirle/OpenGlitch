#pragma once

// The glitch arrangement as regions: an effect from a start to an end, in
// musical ticks. Positions are 16ths x ticksPerSixteenth, so they stay put on
// the beat when the tempo changes, and 240 divides evenly into the 1/32 and
// 1/16-triplet snaps. Pure data and functions, shared by the processor, the
// editor and the tests; nothing here allocates on the audio thread.

#include <juce_core/juce_core.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace glitch
{
constexpr int ticksPerSixteenth = 240;
constexpr int tieValue = 10; // the step value meaning "carry on": a region's interior

struct Region
{
    std::int32_t start = 0;            // ticks: song position (Song), or position in the pattern (Loop)
    std::int32_t length = ticksPerSixteenth;
    std::int8_t effect = 1;            // 1..9
    // Loop only: the region continues whatever sounds at the end of the loop
    // (left there by the rotate buttons), so it plays without a new trigger.
    bool continuation = false;

    std::int32_t end() const noexcept { return start + length; } // exclusive
    bool contains (std::int64_t tick) const noexcept { return tick >= start && tick < end(); }
    bool operator== (const Region& o) const noexcept
    {
        return start == o.start && length == o.length && effect == o.effect && continuation == o.continuation;
    }
    bool operator!= (const Region& o) const noexcept { return ! (*this == o); }
};

using RegionList = std::vector<Region>;

inline bool isEffect (int v) noexcept { return v >= 1 && v <= 9; }

// Sorts, clamps to [0, limit), drops anything that isn't a playable region,
// and resolves overlaps (a later region trims the one before it), so every
// list the engine sees is sorted and disjoint.
inline void normalise (RegionList& rs, std::int32_t limit)
{
    rs.erase (std::remove_if (rs.begin(), rs.end(),
                              [limit] (const Region& r)
                              {
                                  return ! isEffect (r.effect) || r.length <= 0 || r.start < 0 || r.start >= limit;
                              }),
              rs.end());
    std::stable_sort (rs.begin(), rs.end(), [] (const Region& a, const Region& b) { return a.start < b.start; });
    for (size_t i = 0; i < rs.size(); ++i)
    {
        rs[i].length = std::min (rs[i].length, limit - rs[i].start);
        if (i + 1 < rs.size() && rs[i].end() > rs[i + 1].start)
            rs[i].length = rs[i + 1].start - rs[i].start;
    }
    rs.erase (std::remove_if (rs.begin(), rs.end(), [] (const Region& r) { return r.length <= 0; }), rs.end());
}

// Index of the region covering tick in a sorted, disjoint array, or -1.
inline int firstStartingAfter (const Region* rs, int count, std::int64_t tick) noexcept;

inline int regionIndexAt (const Region* rs, int count, std::int64_t tick) noexcept
{
    const int next = firstStartingAfter (rs, count, tick);
    return (next > 0 && rs[next - 1].contains (tick)) ? next - 1 : -1;
}

// Index of the first region that starts after tick (count if none).
inline int firstStartingAfter (const Region* rs, int count, std::int64_t tick) noexcept
{
    int lo = 0, hi = count;
    while (lo < hi)
    {
        const int mid = (lo + hi) / 2;
        if (rs[mid].start <= tick)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}

inline int regionIndexAt (const RegionList& rs, std::int64_t tick) noexcept
{
    return regionIndexAt (rs.data(), (int) rs.size(), tick);
}

// --- 16th cells -------------------------------------------------------------
// The step grid the plugin used before regions (0 dry, 1..9 trigger, 10 Tie):
// still how old sessions are stored, and how the editor edits until it works
// in ticks itself.

// wrapLength > 0 is a loop: Ties at its start continue the region sounding at
// its end. keepOrphanLead keeps such leading Ties as a continuation even when
// nothing sounds at the end (the engine then carries on dry), which is what
// the stored pattern needs; the editor drops them as empty lane instead.
inline RegionList regionsFromCells (const std::vector<int>& cells, int wrapLength, bool keepOrphanLead = false)
{
    const int n = (int) cells.size();
    constexpr int T = ticksPerSixteenth;
    RegionList out;
    int i = 0;

    if (wrapLength > 0 && n > 0 && cells[0] == tieValue)
    {
        wrapLength = std::min (wrapLength, n);
        int lead = 0;
        while (lead < n && cells[(size_t) lead] == tieValue)
            ++lead;
        // Walk back from the loop end over its Ties to the trigger that sounds there.
        int owner = 0;
        for (int t = wrapLength - 1; t >= lead; --t)
        {
            if (cells[(size_t) t] != tieValue)
            {
                owner = cells[(size_t) t];
                break;
            }
        }
        if (isEffect (owner) || keepOrphanLead)
            out.push_back ({ 0, lead * T, (std::int8_t) (isEffect (owner) ? owner : 1), true });
        i = lead;
    }

    while (i < n)
    {
        if (! isEffect (cells[(size_t) i]))
        {
            ++i; // dry, or a Tie with nothing to continue
            continue;
        }
        int length = 1;
        while (i + length < n && cells[(size_t) (i + length)] == tieValue)
            ++length;
        out.push_back ({ i * T, length * T, (std::int8_t) cells[(size_t) i], false });
        i += length;
    }
    return out;
}

// Regions back to cells. A region off the 16th grid covers every cell it touches.
inline std::vector<int> cellsFromRegions (const RegionList& rs, size_t size)
{
    std::vector<int> c (size, 0);
    const int n = (int) size;
    constexpr int T = ticksPerSixteenth;
    for (const auto& r : rs)
    {
        const int first = r.start / T;
        const int last = (r.end() + T - 1) / T; // exclusive
        if (first < 0 || first >= n)
            continue;
        c[(size_t) first] = r.continuation ? tieValue : r.effect;
        for (int k = first + 1; k < last && k < n; ++k)
            c[(size_t) k] = tieValue;
    }
    return c;
}

// --- saved form -------------------------------------------------------------
// "start:length:effect" per region, ":c" appended for a continuation,
// space separated: compact, and an empty song costs nothing.
inline juce::String regionsToString (const RegionList& rs)
{
    juce::String s;
    s.preallocateBytes (rs.size() * 16);
    for (const auto& r : rs)
    {
        if (s.isNotEmpty())
            s << ' ';
        s << (int) r.start << ':' << (int) r.length << ':' << (int) r.effect;
        if (r.continuation)
            s << ":c";
    }
    return s;
}

inline RegionList regionsFromString (const juce::String& text, std::int32_t limit)
{
    RegionList rs;
    for (const auto& token : juce::StringArray::fromTokens (text, " ", ""))
    {
        const auto parts = juce::StringArray::fromTokens (token, ":", "");
        if (parts.size() < 3)
            continue;
        Region r;
        r.start = parts[0].getIntValue();
        r.length = parts[1].getIntValue();
        r.effect = (std::int8_t) juce::jlimit (0, 127, parts[2].getIntValue());
        r.continuation = parts.size() > 3 && parts[3] == "c";
        rs.push_back (r);
    }
    normalise (rs, limit);
    return rs;
}

// --- swing ------------------------------------------------------------------
// Swing stretches the first 16th of every 8th and squeezes the second, so
// the off-beat 16th lands late by `swing` of a 16th and positions between
// grid lines move in proportion. `position` and the result are in 16ths.
inline double swungPosition (double position, double swing) noexcept
{
    const double eighth = std::floor (position * 0.5) * 2.0;
    const double q = position - eighth;
    return eighth + (q <= 1.0 ? q * (1.0 + swing) : (1.0 + swing) + (q - 1.0) * (1.0 - swing));
}

// --- handing regions to the audio thread ------------------------------------
// A fixed-capacity copy of a region list: the audio thread reads it without
// locks or allocation.
template <int Capacity>
struct RegionSnapshot
{
    static constexpr int capacity = Capacity;
    int count = 0;
    std::array<Region, (size_t) Capacity> items {};

    void assign (const RegionList& rs) noexcept
    {
        count = std::min ((int) rs.size(), Capacity);
        std::copy (rs.begin(), rs.begin() + count, items.begin());
    }
};

// Single writer, single reader, wait-free: the writer fills back() and
// publishes it; the reader's acquire() picks up the newest published copy
// and keeps it until its next acquire. Three slots mean neither side ever
// waits for or touches the copy the other is using.
template <typename T>
class TripleBuffer
{
public:
    TripleBuffer()
    {
        for (auto& s : slots)
            s = std::make_unique<T>();
    }

    T& back() noexcept { return *slots[(size_t) backIndex]; } // writer only

    void publish() noexcept // writer only
    {
        backIndex = middle.exchange (backIndex | freshBit, std::memory_order_acq_rel) & indexMask;
    }

    const T& acquire() noexcept // reader only
    {
        if ((middle.load (std::memory_order_relaxed) & freshBit) != 0)
            frontIndex = middle.exchange (frontIndex, std::memory_order_acq_rel) & indexMask;
        return *slots[(size_t) frontIndex];
    }

private:
    static constexpr int freshBit = 4, indexMask = 3;
    std::array<std::unique_ptr<T>, 3> slots;
    std::atomic<int> middle { 1 };
    int backIndex = 0, frontIndex = 2;
};
} // namespace glitch
