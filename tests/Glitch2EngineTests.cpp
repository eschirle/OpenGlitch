// The effects (Glitch2Engine.h), driven directly. The input is a ramp
// that encodes time, so an output sample says which moment is being played.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <set>
#include <vector>

#include "Glitch2Engine.h"

namespace
{
constexpr int SR = 48000;
constexpr double sixteenth = 6000.0; // samples, at 120 BPM

struct Rig
{
    std::unique_ptr<glitch2::Engine> engine = std::make_unique<glitch2::Engine>();
    glitch2::Settings settings;

    Rig() { engine->prepare (SR); }

    // Channel 0 and 1 of `length` samples of input(i), after the triggers given.
    std::array<std::vector<float>, 2> run (int length, float (*input) (int), int block = 512)
    {
        std::vector<float> in ((size_t) length);
        for (int i = 0; i < length; ++i)
            in[(size_t) i] = input (i);
        std::array<std::vector<float>, 2> out { std::vector<float> ((size_t) length), std::vector<float> ((size_t) length) };
        for (int i = 0; i < length; i += block)
            engine->process (&in[(size_t) i], &in[(size_t) i], &out[0][(size_t) i], &out[1][(size_t) i],
                             std::min (block, length - i), settings, 120.0);
        return out;
    }
};

float ramp (int i) { return (float) i / 262144.0f; }
double timeOf (float v) { return (double) v * 262144.0; }
float tone (int i) { return 0.5f * std::sin (0.0288f * (float) i); } // 220 Hz
float full (int) { return 0.5f; }

float largestStep (const std::vector<float>& v, int from, int to)
{
    float most = 0.0f;
    for (int i = from + 1; i < to; ++i)
        most = std::max (most, std::abs (v[(size_t) i] - v[(size_t) i - 1]));
    return most;
}
} // namespace

TEST_CASE ("glitch2: idle passes the input through bit for bit", "[glitch2]")
{
    Rig rig;
    rig.engine->trigger (0, 0.0, 100);
    const auto out = rig.run (4096, tone);
    for (int i = 0; i < 4096; ++i)
        REQUIRE (! (std::abs (out[0][(size_t) i] - tone (i)) > 0.0f));
}

TEST_CASE ("glitch2: tape stop winds down across the whole region", "[glitch2]")
{
    Rig rig;
    rig.engine->trigger (1, 4 * sixteenth, 0);
    const auto out = rig.run (24000, ramp);
    // Where a playhead moving at 1 - S(t) is, half way and three quarters in.
    REQUIRE (std::abs (timeOf (out[0][12000]) - 8733.0) < 5.0);
    REQUIRE (std::abs (timeOf (out[0][18000]) - 9515.2) < 5.0); // below 1% speed it fades out
    REQUIRE (std::abs (out[0][23999]) < 0.001f);                   // and silence, not a held level
}

TEST_CASE ("glitch2: retrigger goes from 1/64 to 1/16 repeats without clicks", "[glitch2]")
{
    Rig rig;
    rig.settings.retrigGlide = 0.25; // of the bar
    rig.engine->trigger (3, 16 * sixteenth, 0);
    const auto out = rig.run (60000, ramp);
    std::vector<int> restarts;
    for (int i = 100; i < 60000; ++i)
        if (timeOf (out[0][(size_t) i]) < 60.0 && (restarts.empty() || i - restarts.back() > 200))
            restarts.push_back (i);
    REQUIRE (restarts.size() > 5);
    REQUIRE (std::abs (restarts[0] - 1500) < 60);                                    // 1/64
    REQUIRE (std::abs (restarts.back() - restarts[restarts.size() - 2] - 6000) < 60); // 1/16

    Rig clicks;
    clicks.engine->trigger (3, 16 * sixteenth, 0);
    REQUIRE (largestStep (clicks.run (48000, tone)[0], 0, 48000) < 0.05f);
}

TEST_CASE ("glitch2: retrigger's glide is a share of the region", "[glitch2]")
{
    // Where each repeat starts, in a region of n samples.
    auto starts = [] (double glide, int n)
    {
        Rig rig;
        rig.settings.retrigGlide = glide;
        rig.engine->trigger (3, n, 0);
        const auto out = rig.run (n, ramp);
        std::vector<int> found { 0 };
        for (int i = 200; i < n; ++i)
            if (timeOf (out[0][(size_t) i]) < 60.0 && i - found.back() > 200)
                found.push_back (i);
        return found;
    };
    // Each repeat is as long as the glide says at its start.
    for (int n : { 6000, 24000, 96000 })
        for (double glide : { 0.5, 1.0, 2.0 })
        {
            INFO ("region " << n << " glide " << glide);
            const auto s = starts (glide, n);
            REQUIRE (s.size() > 2);
            for (size_t k = 1; k < s.size(); ++k)
            {
                const double done = std::min (1.0, s[k - 1] / (glide * n));
                REQUIRE (std::abs (s[k] - s[k - 1] - (1500.0 + 4500.0 * done)) < 60.0);
            }
        }
    // None: one repeat at the initial length, then the final one.
    const auto s = starts (0.0, 24000);
    REQUIRE (std::abs (s[1] - 1500) < 60);
    REQUIRE (std::abs (s[2] - s[1] - 6000) < 60);
}

TEST_CASE ("glitch2: retrigger's decay goes by the region's length", "[glitch2]")
{
    for (int n : { 6000, 24000, 96000 })
        for (double decay : { 0.0, 0.5, 1.0, 2.0 })
        {
            INFO ("region " << n << " decay " << decay);
            Rig rig;
            rig.settings.retrigDecay = decay;
            rig.engine->trigger (3, n, 0);
            const auto out = rig.run (n, full);
            for (double at : { 0.25, 0.5, 0.75, 0.99 })
                REQUIRE (std::abs (out[0][(size_t) (at * n)] - 0.5 * std::max (0.0, 1.0 - decay * at)) < 0.001);
        }
}

TEST_CASE ("glitch2: retrigger pitch changes the speed of every repeat, not its length", "[glitch2]")
{
    // The region starts 12000 samples in, with 1/16 repeats throughout.
    for (double pitch : { 0.25, 0.5, 1.5, 2.0 })
    {
        INFO ("pitch " << pitch);
        Rig rig;
        rig.settings.retrigStart = rig.settings.retrigEnd = 0.25;
        rig.settings.retrigPitch = pitch;
        rig.engine->trigger (3, 8 * sixteenth, 12000);
        const auto out = rig.run (48000, ramp);
        for (int repeat = 0; repeat < 5; ++repeat)
        {
            const int start = 12000 + repeat * 6001;
            const double a = timeOf (out[0][(size_t) start + 1000]), b = timeOf (out[0][(size_t) start + 5000]);
            REQUIRE (std::abs (b - a - 4000.0 * pitch) < 1.0);
            // Slower starts at the region; faster ends where the first repeat did.
            REQUIRE (std::abs (a - 1000.0 * pitch - (pitch < 1.0 ? 12000.0 : 18000.0 - 6000.0 * pitch)) < 60.0);
        }

        Rig clicks;
        clicks.settings.retrigPitch = pitch;
        clicks.engine->trigger (3, 16 * sixteenth, 12000);
        REQUIRE (largestStep (clicks.run (60000, tone)[0], 0, 60000) < 0.06f);
    }
}

TEST_CASE ("glitch2: reverser plays what came before the region backwards, once", "[glitch2]")
{
    Rig rig;
    rig.engine->trigger (5, 4 * sixteenth, 48000);
    const auto out = rig.run (72000, ramp);
    for (int i = 48100; i < 72000; ++i)
        REQUIRE (std::abs (timeOf (out[0][(size_t) i]) - (47999 - (i - 48000))) < 0.01);
}

TEST_CASE ("glitch2: reverser starts again from the present every LENGTH", "[glitch2]")
{
    Rig rig;
    rig.settings.revLength = 0.25;
    rig.engine->trigger (5, 4 * sixteenth, 48000);
    const auto out = rig.run (72000, ramp);
    for (int i = 48100; i < 72000; ++i)
        if ((i % 6000) > 100) // past the crossfade
            REQUIRE (std::abs (timeOf (out[0][(size_t) i]) - (i - i % 6000 - 1 - i % 6000)) < 0.01);
}

TEST_CASE ("glitch2: reverser's bounce goes back and returns over the same audio", "[glitch2]")
{
    for (double length : { -1.0, 0.25 })
    {
        INFO ("length " << length);
        const int trip = length < 0.0 ? 24000 : 6000;
        Rig rig;
        rig.settings.revLength = length;
        rig.settings.revBounce = true;
        rig.engine->trigger (5, 4 * sixteenth, 48000);
        const auto out = rig.run (72000, ramp);
        for (int i = 48100; i < 72000; ++i)
        {
            const int j = i % trip, back = std::min (j, trip - j);
            REQUIRE (std::abs (timeOf (out[0][(size_t) i]) - (47999 - back)) < 2.0);
        }
    }
}

TEST_CASE ("glitch2: reverser plays silence from before playback started", "[glitch2]")
{
    Rig rig;
    rig.run (48000, full);
    rig.engine->forget(); // playback starts
    rig.engine->trigger (5, 4 * sixteenth, 0);      // nothing before it
    rig.engine->trigger (0, 0.0, 24000);
    rig.engine->trigger (5, 8 * sixteenth, 24000);  // half as much as it needs
    const auto out = rig.run (72000, full);
    for (int i = 100; i < 23990; ++i)
        REQUIRE (std::abs (out[0][(size_t) i]) < 1e-6f);
    for (int i = 24100; i < 47800; ++i)
        REQUIRE (std::abs (out[0][(size_t) i] - 0.5f) < 1e-6f);
    for (int i = 48010; i < 71900; ++i)
        REQUIRE (std::abs (out[0][(size_t) i]) < 1e-6f);
}

TEST_CASE ("glitch2: reverser doesn't click", "[glitch2]")
{
    for (double length : { -1.0, 0.25, 4.0 / 256.0 })
        for (bool bounce : { false, true })
        {
            INFO ("length " << length << " bounce " << bounce);
            Rig rig;
            rig.settings.revLength = length;
            rig.settings.revBounce = bounce;
            for (int k = 0; k < 4; ++k) // back to back, off the tone's period
                rig.engine->trigger (5, 11003.0, 30011 + k * 11003);
            rig.engine->trigger (0, 0.0, 30011 + 4 * 11003);
            REQUIRE (largestStep (rig.run (90000, tone)[0], 0, 90000) < 0.06f);
        }
}

TEST_CASE ("glitch2: stretcher slows time and keeps the pitch", "[glitch2]")
{
    Rig rig;
    rig.settings.strSmooth = 0.0;
    rig.engine->trigger (9, 8 * sixteenth, 0);
    const auto out = rig.run (48000, ramp);
    // Inside a grain time runs at normal speed; from grain to grain at 0.25x.
    REQUIRE (std::abs (timeOf (out[0][24900]) - timeOf (out[0][24400]) - 500.0) < 3.0);
    REQUIRE (std::abs (timeOf (out[0][36100]) - timeOf (out[0][24100]) - 3000.0) < 3.0);
}

TEST_CASE ("glitch2: without KEEP PITCH the stretcher slows down like tape", "[glitch2]")
{
    for (double speed : { 0.25, 0.5, 1.0 })
    {
        INFO ("speed " << speed);
        Rig rig;
        rig.settings.strKeepPitch = false;
        rig.settings.strSpeed = speed;
        rig.settings.strGrain = 3.0; // unused
        rig.engine->trigger (9, 8 * sixteenth, 0);
        const auto out = rig.run (40000, ramp);
        for (int i = 100; i < 40000; i += 77) // every moment, not just on average
            REQUIRE (std::abs (timeOf (out[0][(size_t) i]) - i * speed) < 0.1);
    }
    // Stopped, it falls silent instead of holding a level.
    Rig rig;
    rig.settings.strKeepPitch = false;
    rig.settings.strSpeed = 0.0;
    rig.engine->trigger (9, 8 * sixteenth, 0);
    REQUIRE (std::abs (rig.run (4000, full)[0][3000]) < 1.0e-6f);
}

TEST_CASE ("glitch2: switching KEEP PITCH while the stretcher plays doesn't click", "[glitch2]")
{
    Rig rig;
    rig.engine->trigger (9, 32 * sixteenth, 0);
    std::vector<float> in (512), l (512), r (512), out;
    for (int b = 0; b < 200; ++b)
    {
        for (int i = 0; i < 512; ++i)
            in[(size_t) i] = tone (b * 512 + i);
        rig.settings.strKeepPitch = b % 10 < 5;
        rig.engine->process (in.data(), in.data(), l.data(), r.data(), 512, rig.settings, 120.0);
        out.insert (out.end(), l.begin(), l.end());
    }
    REQUIRE (largestStep (out, 0, (int) out.size()) < 0.05f);
}

TEST_CASE ("glitch2: gater opens for DUTY of every step, with soft edges", "[glitch2]")
{
    for (double step : { 0.25, 1.0 / 3.0 })
        for (double duty : { 0.05, 0.2, 0.5, 0.95 })
            for (double smooth : { 0.0, 0.05, 1.0 })
            {
                INFO ("step " << step << " duty " << duty << " smooth " << smooth);
                Rig rig;
                rig.settings.gateStep = step;
                rig.settings.gateDuty = duty;
                rig.settings.gateSmooth = smooth;
                rig.engine->trigger (7, 16 * sixteenth, 0);
                const auto out = rig.run (72000, full)[0];
                const int length = (int) std::lround (step * 24000.0), on = (int) std::lround (length * duty);
                for (int k = 1; k * length < 72000; ++k)
                {
                    // All the way open as it's about to close, and the other way round.
                    REQUIRE (std::abs (out[(size_t) (k * length + on - 2)] - 0.5f) < 0.002f);
                    REQUIRE (std::abs (out[(size_t) (k * length - 2)]) < 0.002f);
                }
                REQUIRE (largestStep (out, 0, 72000) < 0.022f); // a 1 ms fade
            }
}

TEST_CASE ("glitch2: delay echoes at FEEDBACK's level, and each repeat is as much quieter", "[glitch2]")
{
    Rig rig;
    rig.engine->trigger (8, 16 * sixteenth, 0);
    const auto out = rig.run (24000, [] (int i) { return i >= 200 && i < 1200 ? tone (i - 200) : 0.0f; })[0];
    auto peak = [&] (int from) { return *std::max_element (out.begin() + from, out.begin() + from + 1100); };
    REQUIRE (std::abs (peak (200) - 0.5f) < 0.001f);
    REQUIRE (std::abs (peak (6200) - 0.25f) < 0.005f);
    REQUIRE (std::abs (peak (12200) - 0.125f) < 0.005f);
    REQUIRE (std::abs (peak (18200) - 0.0625f) < 0.005f);
}

TEST_CASE ("glitch2: delay is heard for one more echo after the region, however high the feedback", "[glitch2]")
{
    // Each echo lands a third of a cycle on, so that they never cancel or pile up.
    auto third = [] (int i) { return 0.5f * (float) std::sin (2.0 * glitch2::pi * (27.0 + 1.0 / 3.0) / sixteenth * i); };
    for (double feedback : { 0.5, 0.95 })
        for (int steps : { 1, 2, 8 })
            for (int next : { 0, 7 }) // back to the input, or into a gater that stays open
            {
                INFO ("feedback " << feedback << " steps " << steps << " next " << next);
                Rig rig;
                rig.settings.delayFeedback = feedback;
                rig.settings.gateStep = 8.0;
                const int end = steps * (int) sixteenth;
                rig.engine->trigger (8, end, 0);
                rig.engine->trigger (next, 16 * sixteenth, end);
                const auto out = rig.run (72000, third)[0];
                auto echo = [&] (int from, int to)
                {
                    float most = 0.0f;
                    for (int i = from; i < to; ++i)
                        most = std::max (most, std::abs (out[(size_t) i] - third (i)));
                    return most;
                };
                REQUIRE (echo (end + 5000, end + 5900) > 0.075f);
                REQUIRE (echo (end + 6000 + 150, 72000) < 1.0e-6f);
                REQUIRE (largestStep (out, 0, 72000) < 0.045f); // no clicks
            }
}

TEST_CASE ("glitch2: SMOOTH sets how long regions take to blend", "[glitch2]")
{
    // A closed gate against a steady input shows the fade itself.
    auto fadeTime = [] (double ms, double span)
    {
        Rig rig;
        rig.settings.smooth = ms;
        rig.settings.strip[7].gain = 0.0;
        rig.engine->trigger (7, span, 1000);
        const auto out = rig.run (6000, full)[0];
        int i = 1000;
        while (i < 6000 && out[(size_t) i] > 1.0e-6f)
            ++i;
        return i - 1000;
    };
    for (double ms : { 1.0, 5.0, 30.0 })
        REQUIRE (std::abs (fadeTime (ms, 6000.0) - ms * 48.0) < 3.0 + ms);
    REQUIRE (std::abs (fadeTime (0.0, 6000.0) - 48) < 4);   // never shorter than 1 ms
    REQUIRE (std::abs (fadeTime (30.0, 480.0) - 480) < 14); // nor longer than the region
}

TEST_CASE ("glitch2: a long SMOOTH doesn't click, even when regions cut it short", "[glitch2]")
{
    for (int effect = 1; effect <= 9; ++effect)
        for (int gap : { 333, 700, 1500 }) // samples from one region to the next
            for (bool claimLonger : { false, true })
            {
                INFO ("effect " << effect << " gap " << gap << " claims longer " << claimLonger);
                auto render = [&] (float (*input) (int))
                {
                    Rig rig;
                    rig.settings.smooth = 30.0;
                    rig.settings.modFreq = 1.0;
                    rig.settings.lofiFreq = 22050.0;
                    rig.settings.lofiBits = 16.0;
                    for (int k = 0; k < 40; ++k)
                        rig.engine->trigger (k % 3 == 2 ? 0 : k % 3 == 1 ? 1 + effect % 9 : effect,
                                             claimLonger ? 6000.0 : (double) gap, 9000 + k * gap);
                    return rig.run (9000 + 45 * gap, input)[0];
                };
                const auto out = render (tone);
                for (float v : out)
                    REQUIRE (std::abs (v) < 1.5f);
                REQUIRE (largestStep (out, 8900, (int) out.size()) < 0.1f);
            }
}

TEST_CASE ("glitch2: delay echoes past the end of a region are half as loud", "[glitch2]")
{
    // A hit every 1/16, so that every echo stands alone at the start of a step.
    auto hits = [] (int i) { return i < 12000 && i % 6000 >= 200 && i % 6000 < 1200 ? tone (i % 6000 - 200) : 0.0f; };
    for (double feedback : { 0.3, 0.5, 0.95 })
        for (int next : { 0, 7, 8 }) // the input, an open gater, or another delay
        {
            INFO ("feedback " << feedback << " next " << next);
            auto render = [&] (int end)
            {
                Rig rig;
                rig.settings.delayFeedback = feedback;
                rig.settings.gateStep = 8.0;
                rig.engine->trigger (8, end, 0);
                rig.engine->trigger (next, 16 * sixteenth, end);
                return rig.run (36000, hits)[0];
            };
            const auto longer = render (24000), ended = render (12000);
            auto peak = [] (const std::vector<float>& v, int from) { return *std::max_element (v.begin() + from, v.begin() + from + 1100); };
            REQUIRE (std::equal (longer.begin(), longer.begin() + 12000, ended.begin())); // inside the region nothing changes
            REQUIRE (peak (longer, 12200) > 0.25f * (float) feedback);
            REQUIRE (std::abs (peak (ended, 12200) / peak (longer, 12200) - 0.5f) < 0.001f);
            REQUIRE (peak (ended, 18200) < 0.001f);
        }

    // The echoes of a delay right after another one are at full level.
    Rig rig;
    rig.engine->trigger (8, 12000, 0);
    rig.engine->trigger (8, 24000, 12000);
    const auto out = rig.run (24000, [] (int i) { return i >= 12000 && i < 13000 ? 0.5f * std::cos (0.05f * (float) (i - 12000)) : 0.0f; })[0];
    REQUIRE (std::abs (*std::max_element (out.begin() + 18060, out.begin() + 19000) - 0.25f) < 0.005f);

    // An echo caught in the middle by the end turns down without a click.
    Rig held;
    held.settings.delayFeedback = 0.95;
    held.engine->trigger (8, 15000, 0);
    held.engine->trigger (0, 0, 15000);
    REQUIRE (largestStep (held.run (30000, tone)[0], 0, 30000) < 0.045f);
}

TEST_CASE ("glitch2: a delay region doesn't repeat the echoes of the one before", "[glitch2]")
{
    // A hit in the first region only, then a second region right after it.
    Rig rig;
    rig.settings.delayFeedback = 0.95;
    rig.engine->trigger (8, 2 * sixteenth, 0);
    rig.engine->trigger (8, 14 * sixteenth, 12000);
    const auto out = rig.run (48000, [] (int i) { return i >= 200 && i < 1200 ? tone (i - 200) : 0.0f; })[0];
    REQUIRE (*std::max_element (out.begin() + 6200, out.begin() + 7300) > 0.4f);
    REQUIRE (*std::max_element (out.begin() + 12200, out.begin() + 13300) > 0.2f); // rings on, at half level
    REQUIRE (*std::max_element (out.begin() + 18200, out.end()) < 0.001f);          // and is gone
}

TEST_CASE ("glitch2: the delay's tail keeps the region's pan and gain", "[glitch2]")
{
    Rig rig;
    rig.settings.strip[8].pan = -1.0;
    rig.engine->trigger (8, 6000, 0);
    rig.engine->trigger (0, 0, 6000);
    const auto out = rig.run (11000, [] (int i) { return i >= 200 && i < 1200 ? tone (i - 200) : 0.0f; });
    REQUIRE (*std::max_element (out[0].begin() + 6200, out[0].begin() + 7300) > 0.15f);
    REQUIRE (*std::max_element (out[1].begin() + 6200, out[1].begin() + 7300) < 0.001f);
}

TEST_CASE ("glitch2: changing the delay time glides", "[glitch2]")
{
    Rig rig;
    rig.engine->trigger (8, 32 * sixteenth, 0);
    std::vector<float> in (512), l (512), r (512), out;
    for (int b = 0; b < 180; ++b)
    {
        for (int i = 0; i < 512; ++i)
            in[(size_t) i] = tone (b * 512 + i);
        rig.settings.delayTime = b >= 60 && b % 40 < 20 ? 0.375 : 0.25;
        rig.engine->process (in.data(), in.data(), l.data(), r.data(), 512, rig.settings, 120.0);
        out.insert (out.end(), l.begin(), l.end());
    }
    REQUIRE (largestStep (out, 0, (int) out.size()) < 0.08f);
}

// How many slices back the shuffler plays in the middle of each slice.
static std::vector<double> slicesBack (Rig& rig, int start, int slices, double slice)
{
    rig.engine->trigger (4, slices * slice, start);
    const auto out = rig.run (start + (int) (slices * slice), ramp);
    std::vector<double> back;
    for (int k = 0; k < slices; ++k)
    {
        const int i = start + (int) ((k + 0.5) * slice);
        back.push_back ((i - timeOf (out[0][(size_t) i])) / slice);
    }
    return back;
}

TEST_CASE ("glitch2: shuffler picks every slice in range equally often, the original included", "[glitch2]")
{
    Rig rig;
    rig.engine->seed (5);
    rig.settings.shufRange = 1.0; // 0 to 4 slices back
    std::array<int, 5> count {};
    bool fromBefore = false, fromInside = false;
    const auto back = slicesBack (rig, 48000, 1000, sixteenth);
    for (size_t k = 0; k < back.size(); ++k)
    {
        const int n = (int) std::lround (back[k]);
        REQUIRE (std::abs (back[k] - n) < 0.001);
        REQUIRE (n >= 0);
        REQUIRE (n <= 4);
        ++count[(size_t) n];
        (n > (int) k ? fromBefore : fromInside) |= n > 0;
    }
    for (int c : count)
        REQUIRE (std::abs (c - 200) < 50);
    REQUIRE (fromBefore);
    REQUIRE (fromInside);
}

TEST_CASE ("glitch2: shuffler works on a region of a single slice", "[glitch2]")
{
    int changed = 0;
    for (int seed = 1; seed <= 200; ++seed)
    {
        Rig rig;
        rig.engine->seed ((std::uint32_t) seed);
        changed += slicesBack (rig, 72000, 1, sixteenth)[0] > 0.5;
    }
    REQUIRE (changed > 160); // 8 slices in 9: RANGE is 2 beats
    REQUIRE (changed < 195);
}

TEST_CASE ("glitch2: shuffler reverses slices, all of them at 100%", "[glitch2]")
{
    for (double chance : { 0.0, 0.5, 1.0 })
    {
        INFO ("chance " << chance);
        Rig rig;
        rig.engine->seed (3);
        rig.settings.shufReverse = chance;
        rig.engine->trigger (4, 200 * sixteenth, 72000);
        const auto out = rig.run (72000 + 1200000, ramp);
        int reversed = 0;
        for (int k = 0; k < 200; ++k)
        {
            const size_t i = (size_t) (72000 + k * 6000);
            const double from = timeOf (out[0][i + 1000]), to = timeOf (out[0][i + 5000]);
            REQUIRE (std::abs (std::abs (to - from) - 4000.0) < 1.0);
            // Backwards or not, it is one whole slice of the recording.
            REQUIRE (std::abs (std::remainder (std::min (from, to) - 1000.0, sixteenth)) < 2.0);
            REQUIRE (std::max (from, to) < (double) i + 6000.0);
            reversed += to < from ? 1 : 0;
        }
        REQUIRE (std::abs (reversed - 200 * chance) <= (chance > 0.0 && chance < 1.0 ? 30 : 0));
    }
}

TEST_CASE ("glitch2: shuffler plays live until playback has a slice to give", "[glitch2]")
{
    Rig rig;
    rig.engine->seed (5);
    rig.run (96000, ramp);
    rig.engine->forget(); // playback starts
    rig.settings.shufReverse = 0.5;
    rig.engine->trigger (4, 32 * sixteenth, 0);
    const auto out = rig.run (180000, ramp);
    for (int i = 0; i < 180000; ++i)
    {
        const double t = timeOf (out[0][(size_t) i]);
        REQUIRE (std::abs (t - std::clamp (t, i < 6000 ? i - 2.0 : -100.0, i + 2.0)) < 0.001);
    }
}

TEST_CASE ("glitch2: shuffler stays inside its recording at slow tempos", "[glitch2]")
{
    for (double bpm : { 20.0, 60.0 })
        for (double size : { 0.25, 1.5 })
        {
            INFO ("bpm " << bpm << " size " << size);
            auto engine = std::make_unique<glitch2::Engine>();
            engine->prepare (8000);
            engine->seed (2);
            glitch2::Settings s;
            s.shufSize = size;
            s.shufRange = 8.0;
            s.shufReverse = 0.5;
            const int n = 8000 * 120;
            std::vector<float> in ((size_t) n), l ((size_t) n), r ((size_t) n);
            for (int i = 0; i < n; ++i)
                in[(size_t) i] = ramp (i);
            engine->trigger (4, n, 0);
            engine->process (in.data(), in.data(), l.data(), r.data(), n, s, bpm);
            // Every sample continues the last one, forwards or backwards,
            // except in the crossfades: at most 2 ms per slice.
            int jumps = 0;
            for (int i = 1; i < n; ++i)
            {
                const double step = std::abs (timeOf (l[(size_t) i]) - timeOf (l[(size_t) i - 1]));
                jumps += std::abs (step - 1.0) > 0.3 ? 1 : 0;
            }
            REQUIRE (jumps < n / (size * 60.0 / bpm * 8000.0) * 17 + 20);
        }
}

TEST_CASE ("glitch2: back-to-back regions and the end of a region crossfade", "[glitch2]")
{
    for (int effect = 1; effect <= 9; ++effect)
    {
        if (effect == 6)
            continue; // steps are the point of the crusher
        INFO ("effect " << effect);
        Rig rig;
        rig.settings.gateDuty = 1.0;
        rig.engine->seed (1);
        for (int k = 0; k < 4; ++k)
            rig.engine->trigger (effect, 7001.0, k * 7001);
        rig.engine->trigger (0, 0.0, 4 * 7001);
        const auto out = rig.run (36000, tone);
        for (int k = 0; k <= 4; ++k) // the joins; an echo may start as abruptly as its recording did
            REQUIRE (largestStep (out[0], std::max (0, k * 7001 - 100), k * 7001 + 100) < 0.06f);
        // The delay's last echo comes first; then it's the plain input again.
        for (int i = 4 * 7001 + (effect == 8 ? 6150 : 60); i < 36000; ++i)
            REQUIRE (! (std::abs (out[0][(size_t) i] - tone (i)) > 0.0f));
    }
}

TEST_CASE ("glitch2: block size doesn't change the sound", "[glitch2]")
{
    for (int effect = 1; effect <= 9; ++effect)
    {
        INFO ("effect " << effect);
        auto render = [effect] (int block)
        {
            Rig rig;
            rig.settings.strGm = 20.0;
            rig.settings.strip[(size_t) effect].filter = 1;
            rig.engine->seed (9);
            rig.engine->trigger (effect, 20000.0, 333);
            return rig.run (24000, tone, block);
        };
        REQUIRE (render (24000) == render (37));
    }
}

TEST_CASE ("glitch2: extreme settings stay finite at every sample rate", "[glitch2]")
{
    for (double rate : { 22050.0, 44100.0, 192000.0 })
        for (int effect = 1; effect <= 9; ++effect)
            for (int extreme = 0; extreme < 2; ++extreme)
            {
                INFO ("rate " << rate << " effect " << effect << " extreme " << extreme);
                const double e = extreme;
                glitch2::Settings s;
                s.tapeMode = extreme * 2;
                s.tapeDown = s.tapeUp = 4.0 / 64.0;
                s.modFm = s.lofiFm = e > 0 ? 10000.0 : -10000.0;
                s.retrigDecay = 2.0 * e;
                s.modOsc = s.modSpread = s.shufReverse = s.gateSmooth = s.strSmooth = e;
                s.gateDuty = 0.05 + 0.9 * e;
                s.retrigPitch = e > 0 ? 2.0 : 0.25;
                s.retrigGlide = 2.0 * e;
                s.retrigStart = s.retrigEnd = s.gateStep = s.delayTime = s.revLength = e > 0 ? 1.5 : 4.0 / 384.0;
                s.shufSize = e > 0 ? 1.5 : 4.0 / 384.0;
                s.shufRange = e > 0 ? 8.0 : 1.0;
                s.lofiBits = 1.0 + 15.0 * e;
                s.lofiUnsigned = extreme == 0;
                s.revBounce = extreme == 0;
                s.delayFeedback = 0.95 * e;
                s.strSpeed = e;
                s.strGm = e * 100.0 - 50.0;
                s.strKeepPitch = extreme == 0;
                s.strip[(size_t) effect] = { 1 + extreme * 3, e > 0 ? 20000.0 : 100.0, e, 1.0, 2.0 };
                auto engine = std::make_unique<glitch2::Engine>();
                engine->prepare (rate);
                const int n = (int) rate; // a second, at 20 BPM for the longest times
                engine->trigger (effect, n * 0.9, 0);
                std::vector<float> in ((size_t) n), l ((size_t) n), r ((size_t) n);
                for (int i = 0; i < n; ++i)
                    in[(size_t) i] = tone (i * 2) * 2.0f;
                engine->process (in.data(), in.data(), l.data(), r.data(), n, s, 20.0);
                float most = 0.0f;
                for (int i = 0; i < n; ++i)
                {
                    REQUIRE (std::isfinite (l[(size_t) i] + r[(size_t) i]));
                    most = std::max ({ most, std::abs (l[(size_t) i]), std::abs (r[(size_t) i]) });
                }
                REQUIRE (most < 100.0f);
            }
}

TEST_CASE ("glitch2: crusher's bits set how many levels there are, and 16 is clean", "[glitch2]")
{
    auto levels = [] (double bits, bool isUnsigned)
    {
        Rig rig;
        rig.settings.lofiFreq = 22050.0;
        rig.settings.lofiBits = bits;
        rig.settings.lofiUnsigned = isUnsigned;
        rig.engine->trigger (6, 48000.0, 0);
        const auto out = rig.run (48000, [] (int i) { return 0.999f * std::sin (0.01f * (float) i); });
        std::set<float> distinct (out[0].begin() + 100, out[0].end());
        for (float v : distinct)
            REQUIRE (std::abs (v) <= 1.001f);
        return distinct.size();
    };
    REQUIRE (levels (2.0, false) == 5); // -1, -0.5, 0, 0.5, 1
    REQUIRE (levels (2.0, true) == 4);  // no zero
    size_t fewer = 0;
    for (double bits : { 1.0, 4.0, 8.0, 12.0 })
    {
        REQUIRE (levels (bits, false) > fewer);
        fewer = levels (bits, false);
    }
    // Above 12, against the held but unquantised input.
    for (bool isUnsigned : { false, true })
        for (double bits : { 13.0, 14.0, 15.0, 15.4, 15.6, 16.0 })
        {
            INFO ("bits " << bits << " unsigned " << isUnsigned);
            Rig rig, clean;
            for (auto* r : { &rig, &clean })
            {
                r->settings.lofiBits = r == &rig ? bits : 16.0;
                r->settings.lofiUnsigned = isUnsigned;
                r->engine->trigger (6, 24000.0, 0);
            }
            const auto a = rig.run (24000, tone)[0], b = clean.run (24000, tone)[0];
            float most = 0.0f;
            for (size_t i = 0; i < a.size(); ++i)
                most = std::max (most, std::abs (a[i] - b[i]));
            REQUIRE (most < 0.0003f); // half a step at 13 bits, with room
        }
}

TEST_CASE ("glitch2: time lists run from long to short", "[glitch2]")
{
    for (const auto* list : { &glitch2::retrigNotes(), &glitch2::stepNotes(), &glitch2::gateNotes() })
        for (size_t i = 1; i < list->size(); ++i)
            REQUIRE ((*list)[i - 1].beats > (*list)[i].beats);
    REQUIRE (glitch2::stepNotes()[(size_t) glitch2::indexOf (glitch2::stepNotes(), "1/16")].name == "1/16");
    REQUIRE (glitch2::reverseNotes()[1].beats < 0.0); // a share of the region

    // Between the notes the lengths run on without gaps, within the same ends.
    for (const auto* list : { &glitch2::tapeNotes(), &glitch2::retrigNotes(), &glitch2::reverseNotes(), &glitch2::gateNotes() })
    {
        const auto& notes = *list;
        for (size_t i = 0; i < notes.size(); ++i)
            REQUIRE (! (std::abs (glitch2::beatsAt (notes, (double) i) - notes[i].beats) > 0.0));
        const double first = glitch2::positionOf (notes, 1000.0), last = (double) notes.size() - 1.0;
        for (double p = first; p < last; p += 0.01)
        {
            const double now = glitch2::beatsAt (notes, p), next = glitch2::beatsAt (notes, p + 0.01);
            REQUIRE (next <= now);
            REQUIRE (next > now * 0.99);
            REQUIRE (std::abs (glitch2::positionOf (notes, now) - p) < 0.0011);
        }
        REQUIRE (! (std::abs (glitch2::positionOf (notes, 0.0) - last) > 0.0));
    }
    REQUIRE (glitch2::beatsAt (glitch2::reverseNotes(), 0.4) < -0.9);
    REQUIRE (glitch2::beatsAt (glitch2::reverseNotes(), 1.8) > 3.9);
}
