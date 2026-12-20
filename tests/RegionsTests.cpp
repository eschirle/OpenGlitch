// The region model (Regions.h): conversions, normalising, the saved form,
// swing, and the triple buffer that hands region lists to the audio thread.
#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <thread>

#include "Regions.h"

using glitch::Region;
using glitch::RegionList;
constexpr int T = glitch::ticksPerSixteenth;

TEST_CASE ("regions: cells convert to regions and back", "[regions]")
{
    const std::vector<int> cells { 3, 10, 10, 0, 7, 0, 10, 9, 10, 0, 0, 0, 0, 0, 0, 0 };
    const auto rs = glitch::regionsFromCells (cells, 0);
    REQUIRE (rs.size() == 3);
    REQUIRE (rs[0] == Region { 0, 3 * T, 3, false });
    REQUIRE (rs[1] == Region { 4 * T, 1 * T, 7, false });
    REQUIRE (rs[2] == Region { 7 * T, 2 * T, 9, false });

    // The Tie after a dry step (cell 6) has nothing to continue: it reads as dry.
    auto expected = cells;
    expected[6] = 0;
    REQUIRE (glitch::cellsFromRegions (rs, cells.size()) == expected);
}

TEST_CASE ("regions: leading Ties of a loop continue the region at its end", "[regions]")
{
    const std::vector<int> wrap { 10, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 5, 10 };
    const auto rs = glitch::regionsFromCells (wrap, 16);
    REQUIRE (rs.size() == 2);
    REQUIRE (rs[0] == Region { 0, 2 * T, 5, true });
    REQUIRE (glitch::cellsFromRegions (rs, 16) == wrap);

    // Nothing sounds at the end: the editor shows empty lane, the stored
    // pattern keeps the Ties (the engine carries on dry, as it always did).
    std::vector<int> orphan (16, 0);
    orphan[0] = orphan[1] = 10;
    REQUIRE (glitch::regionsFromCells (orphan, 16).empty());
    const auto kept = glitch::regionsFromCells (orphan, 16, true);
    REQUIRE (kept.size() == 1);
    REQUIRE (kept[0].continuation);
    REQUIRE (glitch::cellsFromRegions (kept, 16) == orphan);
}

TEST_CASE ("regions: off-grid regions cover the cells they touch", "[regions]")
{
    const RegionList rs { { T + T / 2, T, 6, false } }; // 16th 1.5 to 2.5
    const auto cells = glitch::cellsFromRegions (rs, 4);
    REQUIRE (cells == std::vector<int> { 0, 6, 10, 0 });
}

TEST_CASE ("regions: normalise sorts, clamps and resolves overlaps", "[regions]")
{
    RegionList rs { { 10 * T, 4 * T, 2, false },
                    { 0, 2 * T, 0, false },        // not an effect
                    { 2 * T, 0, 3, false },        // empty
                    { 4 * T, 8 * T, 5, false },    // runs into the next one
                    { -T, 2 * T, 4, false },       // before the start
                    { 15 * T, 4 * T, 7, false } }; // past the limit
    glitch::normalise (rs, 16 * T);
    REQUIRE (rs.size() == 3);
    REQUIRE (rs[0] == Region { 4 * T, 6 * T, 5, false }); // trimmed at 10
    REQUIRE (rs[1] == Region { 10 * T, 4 * T, 2, false });
    REQUIRE (rs[2] == Region { 15 * T, 1 * T, 7, false }); // clamped to the limit
}

TEST_CASE ("regions: lookup finds the covering region", "[regions]")
{
    const RegionList rs { { 0, T, 1, false }, { 4 * T, 2 * T, 2, false }, { 8 * T + 60, 30, 3, false } };
    REQUIRE (glitch::regionIndexAt (rs, 0) == 0);
    REQUIRE (glitch::regionIndexAt (rs, T) == -1);
    REQUIRE (glitch::regionIndexAt (rs, 5 * T + 239) == 1);
    REQUIRE (glitch::regionIndexAt (rs, 6 * T) == -1);
    REQUIRE (glitch::regionIndexAt (rs, 8 * T + 60) == 2);
    REQUIRE (glitch::regionIndexAt (rs, 8 * T + 90) == -1);
    REQUIRE (glitch::firstStartingAfter (rs.data(), 3, 0) == 1);
    REQUIRE (glitch::firstStartingAfter (rs.data(), 3, 9 * T) == 3);
}

TEST_CASE ("regions: the saved form round-trips, off-grid and continuations included", "[regions]")
{
    const RegionList rs { { 0, 2 * T, 4, true }, { 3 * T + 80, 160, 9, false }, { 40 * T, 7 * T, 1, false } };
    const auto text = glitch::regionsToString (rs);
    REQUIRE (glitch::regionsFromString (text, 64 * T) == rs);
    REQUIRE (glitch::regionsToString ({}).isEmpty());
    REQUIRE (glitch::regionsFromString ("garbage 1:2 3:4:5", 64 * T) == RegionList { { 3, 4, 5, false } });
}

TEST_CASE ("regions: swing moves the off-beat 16th and stretches between", "[regions]")
{
    auto swung = [] (double p, double s, double expected) { return std::abs (glitch::swungPosition (p, s) - expected) < 1e-12; };
    REQUIRE (swung (0.0, 0.5, 0.0));
    REQUIRE (swung (1.0, 0.5, 1.5));  // the off-beat lands half a 16th late
    REQUIRE (swung (2.0, 0.5, 2.0));  // the next 8th is untouched
    REQUIRE (swung (0.5, 0.5, 0.75)); // first half stretched
    REQUIRE (swung (1.5, 0.5, 1.75)); // second half squeezed
    REQUIRE (swung (5.0, 0.2, 5.2));
    REQUIRE (swung (5.0, 0.0, 5.0));
}

TEST_CASE ("regions: the triple buffer hands over whole lists, never torn", "[regions]")
{
    using Snapshot = glitch::RegionSnapshot<64>;
    glitch::TripleBuffer<Snapshot> buffer;
    REQUIRE (buffer.acquire().count == 0);

    // Each published list is n regions all carrying effect n % 9 + 1: a torn
    // read would mix counts and effects.
    std::atomic<bool> done { false };
    std::atomic<int> torn { 0 }, reads { 0 };
    std::thread reader ([&]
    {
        while (! done.load())
        {
            const auto& snap = buffer.acquire();
            const int expected = snap.count % 9 + 1;
            for (int i = 0; i < snap.count; ++i)
                if (snap.items[(size_t) i].effect != expected)
                    torn.fetch_add (1);
            reads.fetch_add (1);
        }
    });

    for (int n = 1; n <= 20000; ++n)
    {
        RegionList rs;
        const int count = n % 64;
        for (int i = 0; i < count; ++i)
            rs.push_back ({ i * T, T, (std::int8_t) (count % 9 + 1), false });
        buffer.back().assign (rs);
        buffer.publish();
    }
    done = true;
    reader.join();
    REQUIRE (torn.load() == 0);
    REQUIRE (reads.load() > 0);
    REQUIRE (buffer.acquire().count == 20000 % 64); // the reader ends on the newest
}

TEST_CASE ("meter: bars and beats in 16ths", "[regions][meter]")
{
    using glitch::Meter;
    REQUIRE (Meter {}.sixteenthsPerBar() == 16);
    REQUIRE (Meter {}.sixteenthsPerBeat() == 4);
    REQUIRE (Meter { 3, 4 }.sixteenthsPerBar() == 12);
    REQUIRE (Meter { 7, 8 }.sixteenthsPerBar() == 14);
    REQUIRE (Meter { 7, 8 }.sixteenthsPerBeat() == 2);   // counted in 8ths
    REQUIRE (Meter { 6, 8 }.sixteenthsPerBeat() == 6);   // compound: dotted quarters
    REQUIRE (Meter { 12, 8 }.sixteenthsPerBeat() == 6);
    REQUIRE (Meter { 3, 8 }.sixteenthsPerBeat() == 2);   // three 8ths, not one dotted beat
    REQUIRE (Meter { 2, 2 }.sixteenthsPerBeat() == 8);
    REQUIRE (Meter { 5, 16 }.sixteenthsPerBar() == 5);

    REQUIRE (glitch::isSupported ({ 4, 4 }));
    REQUIRE (glitch::isSupported ({ 32, 8 }));           // 64 16ths: the longest bar
    REQUIRE_FALSE (glitch::isSupported ({ 33, 8 }));
    REQUIRE_FALSE (glitch::isSupported ({ 7, 32 }));
    REQUIRE_FALSE (glitch::isSupported ({ 0, 4 }));
    REQUIRE_FALSE (glitch::isSupported ({ 3, 3 }));

    REQUIRE (glitch::unpackMeter (glitch::packMeter ({ 12, 8 })) == Meter { 12, 8 });
    REQUIRE (glitch::meterFromString ("7/8", {}) == Meter { 7, 8 });
    REQUIRE (glitch::meterFromString (Meter { 5, 4 }.toString(), {}) == Meter { 5, 4 });
    REQUIRE (glitch::meterFromString ("junk", { 3, 4 }) == Meter { 3, 4 });
}
