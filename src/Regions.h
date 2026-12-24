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
// still a handy way to write a pattern (templates, DICE, tests).

// wrapLength > 0 is a loop: Ties at its start continue the region sounding at
// its end. keepOrphanLead keeps such leading Ties as a continuation even when
// nothing sounds at the end (the engine then carries on dry), which is what
// the stored pattern needs; the editor drops them as empty lane instead.
// cellTicks is the size of one cell: a 16th normally, or 1 to work on a
// pattern tick by tick (the rotate buttons do).
inline RegionList regionsFromCells (const std::vector<int>& cells, int wrapLength, bool keepOrphanLead = false,
                                    int cellTicks = ticksPerSixteenth)
{
    const int n = (int) cells.size();
    const int T = cellTicks;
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

// Regions back to cells. A region off the grid covers every cell it touches.
inline std::vector<int> cellsFromRegions (const RegionList& rs, size_t size, int cellTicks = ticksPerSixteenth)
{
    std::vector<int> c (size, 0);
    const int n = (int) size;
    const int T = cellTicks;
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

// Replaces whatever lies in [from, to) with `with` (regions inside that
// range): regions reaching across its edges keep their outside parts.
inline void replaceRange (RegionList& rs, std::int32_t from, std::int32_t to, const RegionList& with)
{
    RegionList out;
    out.reserve (rs.size() + with.size() + 2);
    for (const auto& r : rs)
    {
        if (r.end() <= from || r.start >= to)
        {
            out.push_back (r);
            continue;
        }
        if (r.start < from)
        {
            auto left = r;
            left.length = from - r.start;
            out.push_back (left);
        }
        if (r.end() > to)
        {
            auto right = r;
            right.start = to;
            right.length = r.end() - to;
            right.continuation = false;
            out.push_back (right);
        }
    }
    for (auto r : with)
    {
        const auto end = std::min (r.end(), to);
        r.start = std::max (r.start, from);
        r.length = end - r.start;
        if (r.length > 0)
            out.push_back (r);
    }
    std::stable_sort (out.begin(), out.end(), [] (const Region& a, const Region& b) { return a.start < b.start; });
    rs = std::move (out);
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

// The inverse: where a swung position (as heard, or as drawn) sits on the
// straight grid the regions are stored on.
inline double unswungPosition (double position, double swing) noexcept
{
    const double eighth = std::floor (position * 0.5) * 2.0;
    const double q = position - eighth;
    return eighth + (q <= 1.0 + swing ? q / (1.0 + swing) : 1.0 + (q - 1.0 - swing) / (1.0 - swing));
}

// --- snap -----------------------------------------------------------------------
// The editor's grid: every edit lands on multiples of one of these,
// counted from each bar line. Off places edges on any tick (1/240 of a
// 16th). The numbers are what sessions save, so new grids go on the end.
enum class Snap { sixteenth = 0, thirtySecond = 1, sixteenthTriplet = 2, off = 3,
                  quarter = 4, eighth = 5, eighthTriplet = 6 };
constexpr int numSnaps = 7;
inline int snapTicks (Snap s) noexcept
{
    switch (s)
    {
        case Snap::quarter:          return ticksPerSixteenth * 4;
        case Snap::eighth:           return ticksPerSixteenth * 2;
        case Snap::eighthTriplet:    return ticksPerSixteenth * 4 / 3;
        case Snap::thirtySecond:     return ticksPerSixteenth / 2;
        case Snap::sixteenthTriplet: return ticksPerSixteenth * 2 / 3;
        case Snap::off:              return 1;
        case Snap::sixteenth:
        default:                     return ticksPerSixteenth;
    }
}
inline const char* snapName (Snap s) noexcept
{
    switch (s)
    {
        case Snap::quarter:          return "1/4";
        case Snap::eighth:           return "1/8";
        case Snap::eighthTriplet:    return "1/8T";
        case Snap::thirtySecond:     return "1/32";
        case Snap::sixteenthTriplet: return "1/16T";
        case Snap::off:              return "Off";
        case Snap::sixteenth:
        default:                     return "1/16";
    }
}

// --- meter ------------------------------------------------------------------------
// One time signature for the whole session. Playback runs on 16ths counted
// from the song start whatever the meter, so the meter only groups them into
// bars and beats: the timeline's ruler, zoom and scrolling, Song mode's bar
// edits, and the "bar" LFO rates. Denominators 2, 4, 8 and 16; a bar holds
// 1-64 16ths.
struct Meter
{
    int numerator = 4, denominator = 4;

    bool operator== (const Meter& o) const noexcept { return numerator == o.numerator && denominator == o.denominator; }
    bool operator!= (const Meter& o) const noexcept { return ! operator== (o); }

    int sixteenthsPerBar() const noexcept { return numerator * 16 / denominator; }
    // Beats as players count them: compound meters (6/8, 9/8, 12/8, ...) in
    // dotted beats, everything else in denominator notes.
    int sixteenthsPerBeat() const noexcept
    {
        const int note = 16 / denominator;
        return denominator >= 8 && numerator > 3 && numerator % 3 == 0 ? note * 3 : note;
    }
    juce::String toString() const { return juce::String (numerator) + "/" + juce::String (denominator); }
};

inline bool isSupported (Meter m) noexcept
{
    const bool denominatorOk = m.denominator == 2 || m.denominator == 4 || m.denominator == 8 || m.denominator == 16;
    return denominatorOk && m.numerator >= 1 && m.sixteenthsPerBar() <= 64;
}

// A meter in one int, for atomics (0 = none).
inline int packMeter (Meter m) noexcept { return m.numerator * 100 + m.denominator; }
inline Meter unpackMeter (int packed) noexcept { return { packed / 100, packed % 100 }; }

// "7/8" -> 7/8; anything unsupported gives the fallback.
inline Meter meterFromString (const juce::String& text, Meter fallback)
{
    const Meter m { text.upToFirstOccurrenceOf ("/", false, false).getIntValue(),
                    text.fromFirstOccurrenceOf ("/", false, false).getIntValue() };
    return isSupported (m) ? m : fallback;
}

// --- how long a region can be -------------------------------------------------
// Effects that play back recent audio read it from a 10 s capture (9.9 s
// usable). How far back they reach grows with the region, so each has a
// longest region that still sounds right; the rest work on live audio and
// have none (0). Milliseconds, from the effect's current settings.
constexpr double captureMs = 9900.0;
inline double maxRegionMs (int effect, double tapestopSpeed, double stretchSpeed) noexcept
{
    switch (effect)
    {
        case 1: return captureMs * 2.0 * std::max (0.1, tapestopSpeed); // reads back length / (2 x speed)
        case 3: return captureMs;                                       // reads back up to its length
        case 5: return captureMs * 0.5;                                 // reads back twice its length
        case 9: return stretchSpeed < 0.999 ? captureMs / (1.0 - stretchSpeed) : 0.0; // length x (1 - speed)
        default: return 0.0;
    }
}

// The same limit in ticks at a tempo (0 = none).
inline std::int32_t maxRegionTicks (int effect, double bpm, double tapestopSpeed, double stretchSpeed) noexcept
{
    const double ms = maxRegionMs (effect, tapestopSpeed, stretchSpeed);
    if (ms <= 0.0 || bpm <= 0.0)
        return 0;
    const double ticks = ms / (15000.0 / bpm) * ticksPerSixteenth;
    return (std::int32_t) std::min (ticks, 2.0e9);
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
