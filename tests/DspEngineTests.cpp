// DSP-level tests: drive the Heavy context directly, no JUCE involved.
#include <catch2/catch_test_macros.hpp>
#include <set>

#include "TestHelpers.h"

using namespace testutil;

TEST_CASE ("engine: demo pattern keeps time and stays finite", "[dsp]")
{
    HeavyHarness h;
    h.set ("host_playing", 1.0f);
    auto out = h.run (2.0);

    REQUIRE (allFinite (out));
    REQUIRE (rms (out) > 0.05f);
    // 120 bpm -> 8 steps/sec -> ~16 playhead events in 2s
    REQUIRE (playheadEvents().size() >= 12);
    REQUIRE (playheadEvents().size() <= 20);
}

TEST_CASE ("engine: bypass is bit-transparent", "[dsp]")
{
    HeavyHarness h;
    h.set ("host_playing", 1.0f);
    h.set ("bypass", 1.0f);
    h.run (0.5);
    std::vector<float> in;
    auto out = h.run (1.0, &in);
    REQUIRE (maxDiff (out, in) < 1e-6f);
}

TEST_CASE ("engine: all-dry grid is near-unity", "[dsp]")
{
    HeavyHarness h;
    h.set ("host_playing", 1.0f);
    h.setAllSteps (0.0f);
    h.run (0.5);
    std::vector<float> in;
    auto out = h.run (1.0, &in);
    REQUIRE (allFinite (out));
    const float ratio = rms (out) / rms (in);
    REQUIRE (ratio > 0.85f);
    REQUIRE (ratio < 1.1f);
}

TEST_CASE ("host_tick: external clock echoes indices and jumps", "[dsp][transport]")
{
    HeavyHarness h;
    h.set ("host_playing", 0.0f);
    h.run (0.2);
    playheadEvents().clear();

    const int sequence[] = { 0, 5, 10, 3, 15, 0 };
    for (int index : sequence)
    {
        h.tick (index);
        h.run (0.05);
    }
    REQUIRE (playheadEvents().size() == 6);
    for (size_t i = 0; i < 6; ++i)
        REQUIRE ((int) playheadEvents()[i].step == sequence[i]);
}

TEST_CASE ("host_tick: mid-block delayMs dispatch", "[dsp][transport]")
{
    HeavyHarness h;
    h.set ("host_playing", 0.0f);
    h.run (0.1);
    playheadEvents().clear();

    h.tick (0, 0.0);
    h.tick (1, 0.5 * 1000.0 * BLOCK / SR);
    h.run ((double) BLOCK / SR);
    REQUIRE (playheadEvents().size() == 2);
}

TEST_CASE ("host_tick: -1 falls back to clean dry", "[dsp][transport]")
{
    HeavyHarness h;
    h.set ("host_playing", 0.0f);
    h.setAllSteps (9.0f);
    for (int i = 0; i < 8; ++i)
    {
        h.tick (i % 16);
        h.run (0.125);
    }
    h.tick (-1);
    h.run (0.3);
    std::vector<float> in;
    auto out = h.run (0.5, &in);
    const float ratio = rms (out) / rms (in);
    REQUIRE (ratio > 0.85f);
    REQUIRE (ratio < 1.1f);
}

TEST_CASE ("clock: pattern length cycles the counter", "[dsp][sequencer]")
{
    HeavyHarness h;
    h.set ("seq_length", 4.0f);
    h.set ("host_playing", 1.0f);
    h.run (2.0);

    std::set<int> seen;
    for (auto& e : playheadEvents())
    {
        REQUIRE (e.step >= 0.0f);
        REQUIRE (e.step <= 3.0f);
        seen.insert ((int) e.step);
    }
    REQUIRE (seen.size() == 4);
    REQUIRE (playheadEvents().size() >= 12); // rate unchanged
}

TEST_CASE ("clock: swing shifts odd steps", "[dsp][sequencer]")
{
    HeavyHarness h;
    h.set ("seq_swing", 0.5f);
    h.set ("host_playing", 1.0f);
    h.run (2.0);
    auto& events = playheadEvents();
    REQUIRE (events.size() >= 8);

    double longGap = 0, shortGap = 0;
    int nLong = 0, nShort = 0;
    for (size_t i = 2; i + 1 < events.size(); ++i)
    {
        const double gap = (double) events[i + 1].sample - events[i].sample;
        if (((int) events[i + 1].step & 1) != 0) { longGap += gap; ++nLong; }
        else { shortGap += gap; ++nShort; }
    }
    REQUIRE (nLong > 0);
    REQUIRE (nShort > 0);
    // full swing at 120 bpm: 9000 vs 3000 samples, one block of slack
    REQUIRE (std::abs (longGap / nLong - 9000.0) < 600.0);
    REQUIRE (std::abs (shortGap / nShort - 3000.0) < 600.0);
}

TEST_CASE ("master filter: three modes shape the wet path", "[dsp][filter]")
{
    auto filteredRms = [] (float type, float freq)
    {
        HeavyHarness h;
        h.setAllSteps (0.0f);
        h.set ("master_filter_type", type);
        h.set ("master_lowpass", freq);
        h.set ("host_playing", 1.0f);
        h.run (0.6); // settle
        return rms (h.run (0.8));
    };

    const float ref = 0.5f / std::sqrt (2.0f); // 220Hz sine input RMS
    REQUIRE (filteredRms (0.0f, 8000.0f) > ref * 0.85f);  // LP@8k passes 220
    REQUIRE (filteredRms (1.0f, 8000.0f) < ref * 0.1f);   // HP@8k kills 220
    REQUIRE (filteredRms (2.0f, 8000.0f) < ref * 0.2f);   // BP@8k rejects 220
    REQUIRE (filteredRms (2.0f, 220.0f) > ref * 0.4f);    // BP@220 passes 220
}

TEST_CASE ("post stage: per-effect pan, filter and envelope shape the wet path", "[dsp][post]")
{
    auto channelRms = [] (const std::vector<float>& v, int ch)
    {
        double s = 0;
        long n = 0;
        for (size_t i = (size_t) ch; i < v.size(); i += 2) { s += (double) v[i] * v[i]; ++n; }
        return (float) std::sqrt (s / (double) n);
    };

    // Pan hard left: right channel starves.
    {
        HeavyHarness h;
        h.setAllSteps (9.0f);
        h.set ("glitch_post_pan", -1.0f);
        h.set ("host_playing", 1.0f);
        h.run (0.5);
        auto out = h.run (1.0);
        REQUIRE (channelRms (out, 0) > channelRms (out, 1) * 3.0f);
    }

    // Post lowpass at 300Hz dims the output.
    {
        HeavyHarness open_, lp;
        for (auto* h : { &open_, &lp }) { h->setAllSteps (9.0f); }
        lp.set ("glitch_post_mode", 1.0f);
        lp.set ("glitch_post_freq", 300.0f);
        open_.set ("host_playing", 1.0f);
        lp.set ("host_playing", 1.0f);
        open_.run (0.5);
        lp.run (0.5);
        REQUIRE (rms (lp.run (1.0)) < rms (open_.run (1.0)) * 0.9f);
    }

    // Full step envelope decays each step: quieter than no envelope.
    {
        HeavyHarness flat, env;
        env.set ("seq_stepenv", 1.0f);
        for (auto* h : { &flat, &env }) { h->setAllSteps (0.0f); h->set ("host_playing", 1.0f); h->run (0.5); }
        REQUIRE (rms (env.run (1.0)) < rms (flat.run (1.0)) * 0.85f);
    }
}

TEST_CASE ("master: drive mix, resonance and filter mix are live", "[dsp][master]")
{
    auto runWith = [] (std::initializer_list<std::pair<const char*, float>> params)
    {
        HeavyHarness h;
        h.setAllSteps (0.0f);
        for (const auto& [name, v] : params)
            h.set (name, v);
        h.set ("host_playing", 1.0f);
        h.run (0.5);
        return h.run (1.0);
    };

    // Full drive distorts; drive mix 0 restores the clean signal.
    auto clean = runWith ({});
    auto driven = runWith ({ { "master_drive", 10.0f } });
    auto parallel0 = runWith ({ { "master_drive", 10.0f }, { "master_drive_mix", 0.0f } });
    REQUIRE (maxDiff (driven, clean) > 0.05f);
    REQUIRE (maxDiff (parallel0, clean) < 0.02f);

    // Resonance audibly rings against the plain filtered path.
    auto plain = runWith ({ { "master_lowpass", 500.0f } });
    auto ringing = runWith ({ { "master_lowpass", 500.0f }, { "master_reso", 1.0f } });
    REQUIRE (maxDiff (ringing, plain) > 0.02f);

    // Filter mix 0 bypasses even a brutal highpass.
    auto hp = runWith ({ { "master_filter_type", 1.0f }, { "master_lowpass", 8000.0f } });
    auto hpBypassed = runWith ({ { "master_filter_type", 1.0f }, { "master_lowpass", 8000.0f },
                                 { "master_filter_mix", 0.0f } });
    REQUIRE (rms (hp) < rms (clean) * 0.2f);
    REQUIRE (rms (hpBypassed) > rms (clean) * 0.8f);
}

TEST_CASE ("effects: the patch plays them all dry, as JUCE plays them", "[dsp][fx]")
{
    for (float effect : { 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f, 9.0f })
    {
        HeavyHarness dry, wet;
        dry.setAllSteps (0.0f);
        wet.setAllSteps (effect);
        dry.set ("host_playing", 1.0f);
        wet.set ("host_playing", 1.0f);
        REQUIRE (maxDiff (dry.run (1.0), wet.run (1.0)) < 1e-6f);
    }
}
