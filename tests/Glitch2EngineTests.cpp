// The Glitch 2 versions of the effects, driven directly. The input is a ramp
// that encodes time, so an output sample says which moment is being played.
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <memory>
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

TEST_CASE ("glitch2: reverser plays half the region forwards, then back", "[glitch2]")
{
    Rig rig;
    rig.engine->trigger (5, 4 * sixteenth, 0);
    const auto out = rig.run (24000, ramp);
    REQUIRE (std::abs (timeOf (out[0][6000]) - 6000.0) < 3.0);
    REQUIRE (std::abs (timeOf (out[0][18000]) - 6000.0) < 3.0);
    REQUIRE (std::abs (timeOf (out[0][23900]) - 100.0) < 3.0);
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

TEST_CASE ("glitch2: gater alternates 1/32 on and off, with soft edges", "[glitch2]")
{
    Rig rig;
    for (size_t i = 0; i < rig.settings.gateLevels.size(); ++i)
        rig.settings.gateLevels[i] = i % 2 == 0 ? 1.0f : 0.0f;
    rig.engine->trigger (7, 8 * sixteenth, 0);
    const auto out = rig.run (24000, full);
    REQUIRE (std::abs (out[0][1500] - 0.5f) < 0.001f);
    REQUIRE (std::abs (out[0][4500]) < 0.001f);
    REQUIRE (std::abs (out[0][7500] - 0.5f) < 0.001f);
    REQUIRE (largestStep (out[0], 0, 24000) < 0.02f);
}

TEST_CASE ("glitch2: delay echoes at half level, then halves, spread on one side", "[glitch2]")
{
    Rig rig;
    rig.settings.delaySpread = 0.5;
    rig.engine->trigger (8, 16 * sixteenth, 0);
    const auto out = rig.run (24000, [] (int i) { return i == 100 ? 0.8f : 0.0f; });
    REQUIRE (std::abs (out[0][100] - 0.8f) < 0.001f);
    REQUIRE (std::abs (out[0][6100] - 0.4f) < 0.01f);
    REQUIRE (std::abs (out[0][12100] - 0.2f) < 0.01f);
    REQUIRE (std::abs (out[1][7600] - 0.4f) < 0.01f); // 1.25x as long
}

TEST_CASE ("glitch2: shuffler replays earlier moments of the region only", "[glitch2]")
{
    Rig rig;
    rig.engine->seed (5);
    rig.engine->trigger (4, 32 * sixteenth, 6000);
    const auto out = rig.run (180000, ramp);
    int moved = 0;
    for (int i = 6100; i < 180000; ++i)
    {
        const double t = timeOf (out[0][(size_t) i]);
        REQUIRE (t > 5990.0); // nothing from before the region
        REQUIRE (t < i + 2.0);
        moved += i - t > 1000.0 ? 1 : 0;
    }
    REQUIRE (moved > 60000);
}

TEST_CASE ("glitch2: back-to-back regions and the end of a region crossfade", "[glitch2]")
{
    for (int effect = 1; effect <= 9; ++effect)
    {
        if (effect == 6)
            continue; // steps are the point of the crusher
        INFO ("effect " << effect);
        Rig rig;
        rig.settings.gateLevels.fill (1.0f);
        rig.engine->seed (1);
        for (int k = 0; k < 4; ++k)
            rig.engine->trigger (effect, 7001.0, k * 7001);
        rig.engine->trigger (0, 0.0, 4 * 7001);
        const auto out = rig.run (36000, tone);
        for (int k = 0; k <= 4; ++k) // the joins; an echo may start as abruptly as its recording did
            REQUIRE (largestStep (out[0], std::max (0, k * 7001 - 100), k * 7001 + 100) < 0.06f);
        for (int i = 4 * 7001 + 60; i < 36000; ++i)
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
            rig.settings.gateLevels = { 1.0f, 0.3f };
            rig.settings.strJitter = 0.5;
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
                s.modOsc = s.modSpread = s.shufRepeat = s.shufReverse = s.gateSmooth = s.strSmooth = s.strJitter = e;
                s.retrigPitch = e > 0 ? 2.0 : 0.25;
                s.retrigGlide = 2.0 * e;
                s.retrigStart = s.retrigEnd = s.gateStep = s.delayTime = s.revTime = e > 0 ? 1.5 : 4.0 / 384.0;
                s.shufMin = s.shufMax = extreme * 6 + 2;
                s.lofiBits = 1.0 + 12.0 * e;
                s.lofiUnsigned = extreme == 0;
                s.revA = 1.0 - e;
                s.revB = e;
                s.delayFeedback = s.delaySend = s.delaySlew = e;
                s.delaySpread = e * 2.0 - 1.0;
                s.strSpeed = e;
                s.strGm = e * 100.0 - 50.0;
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

TEST_CASE ("glitch2: time lists run from long to short", "[glitch2]")
{
    for (const auto* list : { &glitch2::retrigNotes(), &glitch2::stepNotes() })
        for (size_t i = 1; i < list->size(); ++i)
            REQUIRE ((*list)[i - 1].beats > (*list)[i].beats);
    REQUIRE (glitch2::stepNotes()[(size_t) glitch2::indexOf (glitch2::stepNotes(), "1/16")].name == "1/16");
    REQUIRE (glitch2::reverseNotes()[1].beats < 0.0); // a share of the region
}
