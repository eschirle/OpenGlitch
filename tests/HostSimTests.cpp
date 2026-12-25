// Host-simulation tests: drive the full JUCE processor with a fake
// AudioPlayHead (transport, tempo, ppq) the way a DAW does. This is the layer
// pluginval and the DSP tests both miss.
#include <catch2/catch_test_macros.hpp>
#include <atomic>
#include <functional>
#include <set>
#include <thread>

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"
#include "TestHelpers.h"

using testutil::allFinite;
using testutil::maxDiff;
using testutil::rms;

namespace
{
struct FakePlayHead : juce::AudioPlayHead
{
    double bpm = 120.0, ppq = 0.0;
    bool playing = false;
    bool provideBpm = true; // some hosts omit tempo from the process context
    int meterNumerator = 0, meterDenominator = 0; // 0: no time signature reported

    juce::Optional<juce::AudioPlayHead::PositionInfo> getPosition() const override
    {
        juce::AudioPlayHead::PositionInfo info;
        if (provideBpm)
            info.setBpm (bpm);
        if (meterNumerator > 0)
            info.setTimeSignature (juce::AudioPlayHead::TimeSignature { meterNumerator, meterDenominator });
        info.setIsPlaying (playing);
        info.setPpqPosition (ppq);
        return info;
    }
};

struct Harness
{
    static constexpr int SR = 48000, BLOCK = 512;

    juce::ScopedJuceInitialiser_GUI juceInit;
    OpenGlitchAudioProcessor proc;
    FakePlayHead playhead;
    juce::AudioBuffer<float> buffer;
    juce::MidiBuffer midi;
    int sampleIndex = 0;
    int numIn, numOut;

    explicit Harness (bool hosted = true, int numInputs = 2, int numOutputs = 2)
        : buffer (juce::jmax (numInputs, numOutputs), BLOCK),
          numIn (numInputs), numOut (numOutputs)
    {
        if (hosted)
            proc.setPlayHead (&playhead);
        // Real hosts set the play config before preparing; skipping this left
        // getSampleRate() at 0 and once unbounded the transport tick loop.
        proc.setPlayConfigDetails (numIn, numOut, (double) SR, BLOCK);
        proc.prepareToPlay ((double) SR, BLOCK);
    }

    void setParam (const juce::String& id, float value)
    {
        auto* p = proc.apvts.getParameter (id);
        REQUIRE (p != nullptr);
        p->setValueNotifyingHost (p->convertTo0to1 (value));
    }

    // The active loop pattern as 16th cells (0 dry, 1..9 effect, 10 Tie),
    // steps counted from 1. setSteps writes a whole pattern at once: written
    // one by one, a Tie set before its trigger would have nothing to continue.
    void setAllSteps (float v) { proc.setLoopCells (std::vector<int> (16, (int) v)); }
    void setSteps (std::initializer_list<std::pair<int, int>> values)
    {
        auto cells = proc.getLoopCells();
        for (const auto& [n, v] : values)
            cells[(size_t) n - 1] = v;
        proc.setLoopCells (cells);
    }
    int step (int n) const { return proc.getLoopCells()[(size_t) n - 1]; }

    // Processes one block of `size` samples of the deterministic square-ish
    // 220Hz test tone, appending channel-0/1 data to the given vectors.
    void processOne (int size, std::vector<float>& out, std::vector<float>& in)
    {
        for (int i = 0; i < size; ++i, ++sampleIndex)
        {
            const float s = std::sin (2.0f * juce::MathConstants<float>::pi
                                      * 220.0f * (float) sampleIndex / SR);
            const float v = 0.4f * (s > 0.0f ? 1.0f : -1.0f) + 0.1f * s;
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                buffer.setSample (ch, i, ch == 0 ? v : -v);
        }
        juce::AudioBuffer<float> slice (buffer.getArrayOfWritePointers(),
                                        buffer.getNumChannels(), size);
        for (int i = 0; i < size; ++i)
        {
            in.push_back (slice.getSample (0, i));
            in.push_back (slice.getSample (juce::jmin (1, numOut - 1, slice.getNumChannels() - 1), i));
        }

        proc.processBlock (slice, midi);
        midi.clear();

        for (int i = 0; i < size; ++i)
        {
            out.push_back (slice.getSample (0, i));
            out.push_back (slice.getSample (juce::jmin (1, numOut - 1, slice.getNumChannels() - 1), i));
        }

        if (playhead.playing)
            playhead.ppq += (double) size / SR * playhead.bpm / 60.0;
    }

    // Feeds whole BLOCK-sized buffers for `seconds`.
    std::vector<float> run (double seconds, std::vector<float>* inputOut = nullptr)
    {
        const int blocks = (int) (seconds * SR / BLOCK);
        std::vector<float> out, in;
        for (int b = 0; b < blocks; ++b)
            processOne (BLOCK, out, in);
        if (inputOut != nullptr)
            *inputOut = in;
        return out;
    }
};
} // namespace

TEST_CASE ("host: standalone free-run glitches the demo pattern", "[host]")
{
    Harness h (false);
    std::vector<float> in;
    auto out = h.run (2.0, &in);
    REQUIRE (allFinite (out));
    REQUIRE (maxDiff (out, in) > 0.05f);
    REQUIRE (h.proc.getCurrentStep() >= 0);
}

TEST_CASE ("host: playing transport glitches and cycles steps", "[host]")
{
    Harness h;
    h.playhead.playing = true;
    std::vector<float> in, out;
    std::set<int> steps;
    for (int chunk = 0; chunk < 21; ++chunk)
    {
        std::vector<float> i2;
        auto o2 = h.run (0.1, &i2);
        out.insert (out.end(), o2.begin(), o2.end());
        in.insert (in.end(), i2.begin(), i2.end());
        steps.insert (h.proc.getCurrentStep());
    }
    REQUIRE (allFinite (out));
    REQUIRE (maxDiff (out, in) > 0.05f);
    REQUIRE (steps.size() >= 8);
    REQUIRE (*steps.begin() >= 0);
}

TEST_CASE ("host: step index follows ppq after relocate", "[host]")
{
    Harness h;
    h.playhead.playing = true;
    h.playhead.ppq = 1.0; // beat 2 == 16th number 4
    h.run (0.02);
    const int step = h.proc.getCurrentStep();
    REQUIRE (step >= 4);
    REQUIRE (step <= 5);
}

TEST_CASE ("host: transport stop settles to clean dry", "[host]")
{
    Harness h;
    h.playhead.playing = true;
    h.run (1.0);
    h.playhead.playing = false;
    h.run (0.3);
    std::vector<float> in;
    auto out = h.run (0.5, &in);
    REQUIRE (allFinite (out));
    const float ratio = rms (out) / rms (in);
    REQUIRE (ratio > 0.85f);
    REQUIRE (ratio < 1.1f);
    REQUIRE (h.proc.getCurrentStep() < 0);
}

TEST_CASE ("host: bypass is bit-transparent while playing", "[host]")
{
    Harness h;
    h.playhead.playing = true;
    h.setParam ("bypass", 1.0f);
    h.run (0.3);
    std::vector<float> in;
    auto out = h.run (0.5, &in);
    REQUIRE (maxDiff (out, in) < 1e-6f);
}

TEST_CASE ("host: midi note 37 selects pattern B", "[host][midi]")
{
    Harness h;
    h.playhead.playing = true;
    h.midi.addEvent (juce::MidiMessage::noteOn (1, 37, (juce::uint8) 100), 0);
    h.run (0.05);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
    REQUIRE (h.proc.getActivePattern() == 1);
}

TEST_CASE ("host: highpass mode thins the tone through the processor", "[host][filter]")
{
    Harness h;
    h.playhead.playing = true;
    h.setAllSteps (0.0f);
    h.setParam ("master_filter_type", 1.0f);
    h.setParam ("master_lowpass", 8000.0f);
    h.run (0.5);
    std::vector<float> in;
    auto out = h.run (0.5, &in);
    REQUIRE (rms (out) < rms (in) * 0.5f);
}

TEST_CASE ("host: mono track (mono in, mono out) still glitches", "[host][buses]")
{
    Harness h (true, 1, 1);
    h.playhead.playing = true;
    std::vector<float> in;
    auto out = h.run (2.0, &in);
    REQUIRE (allFinite (out));
    REQUIRE (maxDiff (out, in) > 0.05f);
}

TEST_CASE ("host: mono in to stereo out still glitches", "[host][buses]")
{
    Harness h (true, 1, 2);
    h.playhead.playing = true;
    std::vector<float> in;
    auto out = h.run (2.0, &in);
    REQUIRE (allFinite (out));
    REQUIRE (maxDiff (out, in) > 0.05f);
}

TEST_CASE ("host: Ardour lifecycle - processes stopped first, then rolls", "[host][transport]")
{
    Harness h;
    h.run (1.0); // DAWs process constantly; stopped must be clean dry
    std::vector<float> inStopped;
    auto stopped = h.run (0.5, &inStopped);
    REQUIRE (maxDiff (stopped, inStopped) < 0.2f);
    REQUIRE (h.proc.getTransportMode() == OpenGlitchAudioProcessor::hostedStopped);

    h.playhead.playing = true;
    std::vector<float> in;
    auto out = h.run (2.0, &in);
    REQUIRE (maxDiff (out, in) > 0.05f);
    REQUIRE (h.proc.getTransportMode() == OpenGlitchAudioProcessor::hostedPlaying);
    REQUIRE (h.proc.getTickCount() > 0);
}

TEST_CASE ("host: irregular block splits keep the groove", "[host][transport]")
{
    Harness h;
    h.playhead.playing = true;
    // Hosts split buffers at automation points and loop edges - including
    // sizes that are not multiples of Heavy's 8-sample SIMD block.
    const int sizes[] = { 512, 96, 40, 256, 12, 480, 128, 4 };
    std::vector<float> out, in;
    int total = 0;
    for (int i = 0; total < Harness::SR * 2; ++i)
    {
        const int size = sizes[i % 8];
        h.processOne (size, out, in);
        total += size;
    }
    REQUIRE (allFinite (out));
    REQUIRE (maxDiff (out, in) > 0.05f);
}

TEST_CASE ("host: session starting mid-timeline still locks", "[host][transport]")
{
    Harness h;
    h.playhead.playing = true;
    h.playhead.ppq = 12345.0; // deep into a long session
    std::vector<float> in;
    auto out = h.run (2.0, &in);
    REQUIRE (maxDiff (out, in) > 0.05f);
    REQUIRE (h.proc.getCurrentStep() >= 0);
    REQUIRE (h.proc.getCurrentStep() <= 15);
}

TEST_CASE ("host: missing tempo info falls back to 120 and still glitches", "[host][transport]")
{
    Harness h;
    h.playhead.provideBpm = false;
    h.playhead.playing = true;
    std::vector<float> in;
    auto out = h.run (2.0, &in);
    REQUIRE (allFinite (out));
    REQUIRE (maxDiff (out, in) > 0.05f);
}

TEST_CASE ("host: bypass engages and releases cleanly mid-playback", "[host][transport]")
{
    Harness h;
    h.playhead.playing = true;
    h.run (1.0);

    h.setParam ("bypass", 1.0f);
    h.run (0.3);
    std::vector<float> inBypassed;
    auto bypassed = h.run (0.5, &inBypassed);
    REQUIRE (maxDiff (bypassed, inBypassed) < 1e-6f);

    h.setParam ("bypass", 0.0f);
    h.run (0.3);
    std::vector<float> in;
    auto out = h.run (2.0, &in);
    REQUIRE (maxDiff (out, in) > 0.05f); // effects come back
}

// Flush the pattern system's async updater the way a DAW's message loop would.
static void pumpMessages (int ms = 60)
{
    juce::MessageManager::getInstance()->runDispatchLoopUntil (ms);
}

TEST_CASE ("host: clearing the grid mid-playback goes dry", "[host][pattern]")
{
    Harness h;
    h.playhead.playing = true;

    std::vector<float> in;
    auto out = h.run (1.0, &in);
    REQUIRE (maxDiff (out, in) > 0.05f); // demo pattern audibly glitches first

    h.setAllSteps (0.0f); // the CLEAR button
    pumpMessages();
    h.run (0.4); // settle crossfades and tails

    std::vector<float> in2;
    auto out2 = h.run (1.0, &in2);
    const float ratio = rms (out2) / rms (in2);
    REQUIRE (maxDiff (out2, in2) < 0.2f);
    REQUIRE (ratio > 0.85f);
    REQUIRE (ratio < 1.1f);
}

TEST_CASE ("host: painting the grid mid-playback engages effects", "[host][pattern]")
{
    Harness h;
    h.playhead.playing = true;
    h.setAllSteps (0.0f);
    pumpMessages();
    h.run (0.5);
    std::vector<float> inDry;
    auto dry = h.run (1.0, &inDry);
    REQUIRE (maxDiff (dry, inDry) < 0.2f); // empty grid passes clean

    h.setAllSteps (7.0f); // paint gater everywhere
    pumpMessages();
    h.run (0.2);
    std::vector<float> in2;
    auto out2 = h.run (1.0, &in2);
    REQUIRE (maxDiff (out2, in2) > 0.05f); // now audibly chopped
}

TEST_CASE ("host: switching pattern slots changes the audible grid", "[host][pattern]")
{
    Harness h;
    h.playhead.playing = true;

    // Slot A: silence the grid. Slot B: paint gaters.
    h.setAllSteps (0.0f);
    pumpMessages();
    h.setParam ("pattern_select", 1.0f);
    pumpMessages();
    h.setAllSteps (7.0f);
    pumpMessages();
    REQUIRE (h.proc.getActivePattern() == 1);

    // Back to A: it must reload as the cleared grid.
    h.setParam ("pattern_select", 0.0f);
    pumpMessages();
    REQUIRE (h.proc.getActivePattern() == 0);
    for (int i = 1; i <= 16; ++i)
        REQUIRE (h.step (i) == 0);

    h.run (0.4);
    std::vector<float> inA;
    auto outA = h.run (1.0, &inA);
    REQUIRE (maxDiff (outA, inA) < 0.2f); // A plays dry

    h.setParam ("pattern_select", 1.0f);
    pumpMessages();
    for (int i = 1; i <= 16; ++i)
        REQUIRE (h.step (i) == 7);
    h.run (0.2);
    std::vector<float> inB;
    auto outB = h.run (1.0, &inB);
    REQUIRE (maxDiff (outB, inB) > 0.05f); // B glitches
}

TEST_CASE ("host: cleared grid survives a state save/load round-trip", "[host][pattern][state]")
{
    juce::MemoryBlock blob;
    {
        Harness h;
        h.playhead.playing = true;
        h.run (0.2);
        h.setAllSteps (0.0f);
        pumpMessages();
        h.proc.getStateInformation (blob);
    }

    Harness h2;
    h2.proc.setStateInformation (blob.getData(), (int) blob.getSize());
    pumpMessages();
    for (int i = 1; i <= 16; ++i)
        REQUIRE (h2.step (i) == 0);

    h2.playhead.playing = true;
    h2.run (0.4);
    std::vector<float> in;
    auto out = h2.run (1.0, &in);
    REQUIRE (maxDiff (out, in) < 0.2f); // restored session must NOT play the demo
}

TEST_CASE ("host: LFO on the filter audibly animates a dry grid", "[host][lfo]")
{
    Harness still;
    still.playhead.playing = true;
    still.setAllSteps (0.0f);
    auto ref = still.run (1.0);

    Harness h;
    h.playhead.playing = true;
    h.setAllSteps (0.0f);
    h.setParam ("lfo1_target", (float) lfo::filterFreq);
    h.setParam ("lfo1_depth", 1.0f);
    h.setParam ("lfo1_rate", 2.0f); // 1/4
    auto out = h.run (1.0);
    REQUIRE (allFinite (out));
    REQUIRE (maxDiff (out, ref) > 0.05f);
}

TEST_CASE ("host: tie spans run an effect across beats", "[host][span]")
{
    auto runGrid = [] (std::initializer_list<std::pair<int, int>> cells)
    {
        Harness h;
        h.playhead.playing = true;
        h.setAllSteps (0.0f);
        h.setSteps (cells);
        h.run (0.1);
        return h.run (2.0);
    };

    auto dry = runGrid ({});
    auto spanned = runGrid ({ { 1, 1.0f }, { 2, 10.0f }, { 3, 10.0f }, { 4, 10.0f } });
    auto single = runGrid ({ { 1, 1.0f } });
    REQUIRE (maxDiff (spanned, dry) > 0.05f);
    REQUIRE (maxDiff (spanned, single) > 0.02f);
}

TEST_CASE ("host: per-effect output strip is dispatched with the trigger", "[host][post]")
{
    auto channelRms = [] (const std::vector<float>& v, int ch)
    {
        double s = 0;
        long n = 0;
        for (size_t i = (size_t) ch; i < v.size(); i += 2) { s += (double) v[i] * v[i]; ++n; }
        return (float) std::sqrt (s / (double) n);
    };

    Harness h;
    h.playhead.playing = true;
    h.setAllSteps (3.0f);            // retrigger everywhere
    h.setParam ("fx3_pan", -1.0f);   // its strip pans hard left
    h.run (0.5);
    auto out = h.run (1.5);
    REQUIRE (channelRms (out, 0) > channelRms (out, 1) * 2.0f);
}

TEST_CASE ("host: FX dice with a seed is reproducible", "[host][dice]")
{
    auto rollTwice = [] (float seed)
    {
        Harness h;
        h.setParam ("seq_seed", seed);
        h.proc.randomizeFxKnobs();
        std::vector<float> values;
        for (auto* id : { "g2_mod_freq", "g2_gate_step", "fx3_pan", "fx7_post_freq" })
            values.push_back (h.proc.apvts.getRawParameterValue (id)->load());
        return values;
    };

    auto a = rollTwice (42.0f);
    auto b = rollTwice (42.0f);
    auto c = rollTwice (43.0f);
    REQUIRE (a == b);
    REQUIRE (a != c);
}

TEST_CASE ("host: shift rotates the pattern within its length", "[host][shift]")
{
    Harness h;
    h.setAllSteps (0.0f);
    h.setSteps ({ { 1, 3 } });
    h.setParam ("seq_length", 4.0f);
    h.proc.shiftActivePattern (1);
    REQUIRE (h.step (2) == 3);
    h.proc.shiftActivePattern (1);
    h.proc.shiftActivePattern (1);
    h.proc.shiftActivePattern (1); // full cycle within length 4: back to the start
    REQUIRE (h.step (1) == 3);
    REQUIRE (h.step (2) == 0);
}

TEST_CASE ("host: 16 pattern banks, midi note 51 selects the last", "[host][pattern]")
{
    Harness h;
    h.playhead.playing = true;
    h.midi.addEvent (juce::MidiMessage::noteOn (1, 51, (juce::uint8) 100), 0);
    h.run (0.05);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
    REQUIRE (h.proc.getActivePattern() == 15);
}

#include "PluginEditor.h"

namespace
{
constexpr int T16 = glitch::ticksPerSixteenth;

timeline::Limits loopLimits (int lengthSixteenths = 16)
{
    timeline::Limits l;
    l.size = OpenGlitchAudioProcessor::loopTickLimit;
    l.wrapLength = lengthSixteenths * T16;
    return l;
}

timeline::Limits songLimits()
{
    timeline::Limits l;
    l.size = OpenGlitchAudioProcessor::songTickLimit;
    return l;
}
} // namespace

TEST_CASE ("timeline model: leading Ties continue the region wrapping from the loop end", "[ui][timeline]")
{
    using namespace timeline;
    // A span rotated across the loop boundary: steps 15-16 + 1-2 are one tape stop.
    const auto rs = glitch::regionsFromCells ({ 10, 10, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 10 }, 16);
    REQUIRE (rs.front().continuation);
    REQUIRE (rs.front().effect == 1);

    // Untouched by edits elsewhere...
    REQUIRE (moved (rs, loopLimits(), 4 * T16, 6 * T16).front().continuation);
    // ...but once the wrapping region changes it stands on its own.
    const auto recol = recoloured (rs, loopLimits(), 14 * T16, 6);
    REQUIRE_FALSE (recol.front().continuation);
    REQUIRE (recol.front().effect == 1);
}

TEST_CASE ("timeline model: inserting overwrites, trims and keeps the tail", "[ui][timeline]")
{
    using namespace timeline;
    Regions rs;
    rs = drawn (rs, loopLimits(), 7, 0, 8 * T16);          // gater over the first half bar
    rs = drawn (rs, loopLimits(), 3, 6 * T16, 2 * T16);    // drawn right-to-left inside it
    REQUIRE (rs.size() == 3);
    REQUIRE (rs[0] == Region { 0, 2 * T16, 7, false });
    REQUIRE (rs[1] == Region { 2 * T16, 4 * T16, 3, false });
    REQUIRE (rs[2] == Region { 6 * T16, 2 * T16, 7, false }); // the gater's tail retriggers after
}

TEST_CASE ("timeline model: regions land between 16ths", "[ui][timeline]")
{
    using namespace timeline;
    const int thirtySecond = glitch::snapTicks (glitch::Snap::thirtySecond);
    const int triplet = glitch::snapTicks (glitch::Snap::sixteenthTriplet);
    REQUIRE (thirtySecond * 2 == T16);
    REQUIRE (triplet * 3 == 2 * T16);
    REQUIRE (snapDown (T16 + 130, thirtySecond) == T16 + 120);
    REQUIRE (snapNearest (T16 + 50, triplet) == T16 - 80 + triplet); // 320: the third triplet line
    REQUIRE (snapNearest (T16 + 50, T16) == T16);

    Regions rs;
    rs = drawn (rs, songLimits(), 6, 5 * thirtySecond, 8 * thirtySecond);
    REQUIRE (rs.front() == Region { 5 * thirtySecond, 3 * thirtySecond, 6, false });
    rs = moved (rs, songLimits(), 6 * thirtySecond, 7 * triplet);
    REQUIRE (rs.front().start == 7 * triplet);
    REQUIRE (rs.front().length == 3 * thirtySecond);
}

TEST_CASE ("timeline model: coarse grids and grids that restart at each bar", "[ui][timeline]")
{
    using namespace timeline;
    using glitch::Snap;
    REQUIRE (glitch::snapTicks (Snap::quarter) == 4 * T16);
    REQUIRE (glitch::snapTicks (Snap::eighth) == 2 * T16);
    REQUIRE (glitch::snapTicks (Snap::eighthTriplet) * 3 == 4 * T16);
    REQUIRE (juce::String (glitch::snapName (Snap::eighthTriplet)) == "1/8T");
    REQUIRE (juce::String (glitch::snapName (Snap::quarter)) == "1/4");

    // In 4/4 the bar changes nothing: quarters from the song start.
    const int quarter = 4 * T16, bar44 = 16 * T16, bar78 = 14 * T16;
    REQUIRE (snapDown (5 * T16, quarter, bar44) == 4 * T16);
    REQUIRE (snapNearest (7 * T16, quarter, bar44) == 8 * T16);

    // In 7/8, quarters restart at bar 2's downbeat (14 16ths), not at 16.
    REQUIRE (snapDown (14 * T16 + 100, quarter) == 12 * T16);          // without the bar
    REQUIRE (snapDown (14 * T16 + 100, quarter, bar78) == 14 * T16);   // with it
    REQUIRE (snapDown (13 * T16, quarter, bar78) == 12 * T16);         // the bar's short last cell
    REQUIRE (snapNearest (13 * T16 + 200, quarter, bar78) == 14 * T16); // the bar line is nearest
    REQUIRE (snapNearest (12 * T16 + 50, quarter, bar78) == 12 * T16);
    REQUIRE (snapNearest (19 * T16, quarter, bar78) == 18 * T16);
}

TEST_CASE ("timeline gestures snap to quarters from each bar line", "[host][ui][timeline][meter]")
{
    Harness h;
    GlitchTimeline view (h.proc);
    h.proc.setManualMeter ({ 7, 8 });
    h.setParam ("seq_mode", 1.0f);
    view.refresh();

    view.setSnap (glitch::Snap::quarter);
    REQUIRE (h.proc.getTimelineSnap() == glitch::Snap::quarter);
    view.dropEffect (6, 14 * T16 + 300); // just past bar 2's downbeat
    REQUIRE (h.proc.getSongRegions().front() == glitch::Region { 14 * T16, 4 * T16, 6, false });

    view.setSnap (glitch::Snap::eighthTriplet);
    view.dropEffect (3, 2 * T16 + 10);
    const int eighthTriplet = glitch::snapTicks (glitch::Snap::eighthTriplet);
    REQUIRE (h.proc.getSongRegions().front() == glitch::Region { eighthTriplet, eighthTriplet, 3, false });

    // Saved with the session.
    juce::MemoryBlock state;
    h.proc.getStateInformation (state);
    Harness h2;
    h2.proc.setStateInformation (state.getData(), (int) state.getSize());
    REQUIRE (h2.proc.getTimelineSnap() == glitch::Snap::eighthTriplet);
}

TEST_CASE ("timeline model: song regions cross bar lines", "[ui][timeline]")
{
    using namespace timeline;
    Regions song;
    song = drawn (song, songLimits(), 5, 14 * T16, 18 * T16); // reverser from bar 1 beat 4.3 into bar 2
    REQUIRE (song.size() == 1);
    REQUIRE (song[0] == Region { 14 * T16, 4 * T16, 5, false });
    song = moved (song, songLimits(), 15 * T16, 40 * T16);     // grab it anywhere, drop it in bar 3
    REQUIRE (song[0] == Region { 40 * T16, 4 * T16, 5, false });
}

TEST_CASE ("timeline model: an effect's longest region stops the edit", "[ui][timeline]")
{
    using namespace timeline;
    auto limits = songLimits();
    limits.maxLength[5] = 6 * T16; // the reverser may run 6 16ths

    // Drawn too long: stops at the limit.
    auto rs = drawn ({}, limits, 5, 0, 10 * T16);
    REQUIRE (rs.front().length == 6 * T16);

    // Its end dragged out: stops at the limit.
    rs = resized (rs, limits, 0, 0, 9 * T16);
    REQUIRE (rs.front().end() == 6 * T16);

    // Its start dragged back: the start stops, the end stays.
    rs = drawn ({}, limits, 5, 8 * T16, 12 * T16);
    rs = resized (rs, limits, 8 * T16, 0, 12 * T16);
    REQUIRE (rs.front() == Region { 6 * T16, 6 * T16, 5, false });

    // A long gater recoloured to the reverser is cut to the reverser's limit.
    rs = recoloured (drawn ({}, limits, 7, 0, 16 * T16), limits, 0, 5);
    REQUIRE (rs.front().length == 6 * T16);
}

TEST_CASE ("timeline model: lengths read as music and time", "[ui][timeline]")
{
    using timeline::lengthLabel;
    const auto dot = juce::String::fromUTF8 (" \xc2\xb7 ");
    REQUIRE (lengthLabel (3 * T16, 120.0) == "3/16" + dot + "375 ms");
    REQUIRE (lengthLabel (T16 / 2, 120.0) == "1/32" + dot + "63 ms");
    REQUIRE (lengthLabel (2 * T16 / 3, 120.0) == "1/24" + dot + "83 ms");
    REQUIRE (lengthLabel (4 * T16, 120.0) == "1/4" + dot + "500 ms");
    REQUIRE (lengthLabel (20 * T16, 120.0) == "1 bar + 1/4" + dot + "2.50 s");
    // Bars are the meter's: in 3/4 a bar is 12 16ths.
    REQUIRE (lengthLabel (12 * T16, 120.0, 12) == "1 bar" + dot + "1.50 s");
    REQUIRE (lengthLabel (16 * T16, 120.0, 12) == "1 bar + 1/4" + dot + "2.00 s");
    REQUIRE (lengthLabel (24 * T16, 120.0, 12) == "2 bars" + dot + "3.00 s");
}

TEST_CASE ("meter: the DAW's time signature wins, else the manual one", "[host][meter]")
{
    Harness h;
    REQUIRE (h.proc.getMeter() == glitch::Meter { 4, 4 }); // the default
    REQUIRE_FALSE (h.proc.isMeterFromHost());

    h.proc.setManualMeter ({ 3, 4 });
    h.run (0.05);
    REQUIRE (h.proc.getMeter() == glitch::Meter { 3, 4 });
    REQUIRE (h.proc.getSixteenthsPerBar() == 12);

    // The host reports 7/8: it takes over, stopped or playing.
    h.playhead.meterNumerator = 7;
    h.playhead.meterDenominator = 8;
    h.run (0.05);
    REQUIRE (h.proc.isMeterFromHost());
    REQUIRE (h.proc.getMeter() == glitch::Meter { 7, 8 });
    REQUIRE (h.proc.getManualMeter() == glitch::Meter { 3, 4 });

    // One the timeline can't show (a 32nd-note meter) falls back to the manual one.
    h.playhead.meterDenominator = 32;
    h.run (0.05);
    REQUIRE_FALSE (h.proc.isMeterFromHost());
    REQUIRE (h.proc.getMeter() == glitch::Meter { 3, 4 });

    // Unsupported manual meters are ignored.
    h.proc.setManualMeter ({ 5, 3 });
    h.proc.setManualMeter ({ 33, 8 }); // 66 16ths: longer than a bar may be
    REQUIRE (h.proc.getManualMeter() == glitch::Meter { 3, 4 });

    // The manual meter is saved with the session; the host's isn't.
    h.playhead.meterNumerator = 0;
    h.proc.setManualMeter ({ 6, 8 });
    juce::MemoryBlock state;
    h.proc.getStateInformation (state);
    Harness h2;
    h2.proc.setStateInformation (state.getData(), (int) state.getSize());
    REQUIRE (h2.proc.getMeter() == glitch::Meter { 6, 8 });
}

TEST_CASE ("meter: Song mode's bars follow the meter", "[host][meter][song]")
{
    Harness h;
    h.proc.setManualMeter ({ 3, 4 });

    // DICE and CLEAR act on whole 3/4 bars.
    std::vector<int> busy (48, 6);
    h.proc.writeSongCells (0, busy);
    h.proc.clearSongBars (1, 1);
    REQUIRE (h.proc.getSongCell (11) != 0);
    for (int c = 12; c < 24; ++c)
        REQUIRE (h.proc.getSongCell (c) == 0);
    REQUIRE (h.proc.getSongCell (24) != 0);

    h.proc.clearSongBars (0, 4);
    h.setParam ("seq_seed", 7.0f);
    h.proc.randomizeSongBars (1, 1);
    bool any = false;
    for (int c = 0; c < 48; ++c)
    {
        if (c < 12 || c >= 24)
            REQUIRE (h.proc.getSongCell (c) == 0);
        else
            any = any || h.proc.getSongCell (c) != 0;
    }
    REQUIRE (any);

    // The song holds the same 16ths in any meter, so more bars of 3/4.
    REQUIRE (h.proc.getMaxSongBars() == OpenGlitchAudioProcessor::songCells / 12);
    h.proc.setSongBars (5000);
    REQUIRE (h.proc.getSongBars() == OpenGlitchAudioProcessor::songCells / 12);
    h.proc.setManualMeter ({ 4, 4 });
    REQUIRE (h.proc.getSongBars() == OpenGlitchAudioProcessor::songCells / 16);
}

TEST_CASE ("meter: the timeline zooms and scrolls by the meter's bars", "[host][ui][timeline][meter]")
{
    Harness h;
    GlitchTimeline view (h.proc);
    h.proc.setManualMeter ({ 7, 8 });
    h.setParam ("seq_mode", 1.0f);
    view.refresh();
    REQUIRE (view.viewCells() == 14);
    h.proc.setTimelineZoom (2);
    view.refresh();
    REQUIRE (view.viewCells() == 28);
    view.scrollToBar (3);
    REQUIRE (view.viewStart() == 3 * 14);

    // Loop mode fits whole bars: a 16-step pattern in 7/8 shows two bars.
    h.setParam ("seq_mode", 0.0f);
    h.setParam ("seq_length", 16.0f);
    view.refresh();
    REQUIRE (view.viewCells() == 28);
}

TEST_CASE ("timeline gestures edit the loop pattern", "[host][ui][timeline]")
{
    Harness h;
    GlitchTimeline view (h.proc);
    auto step = [&] (int i) { return h.step (i); };
    h.setAllSteps (0.0f);
    view.refresh();

    // Drop a chip on an empty 16th: a one-step region.
    view.dropEffect (3, 4 * T16 + 100);
    REQUIRE (step (5) == 3);
    REQUIRE (step (6) == 0);

    // Stretch it to a beat from its right edge.
    view.resizeRegion (4 * T16, 4 * T16, 8 * T16);
    REQUIRE (step (5) == 3);
    for (int i = 6; i <= 8; ++i)
        REQUIRE (step (i) == 10);
    REQUIRE (step (9) == 0);

    // Dropping onto an existing region recolours it, keeping its span.
    view.dropEffect (6, 6 * T16);
    REQUIRE (step (5) == 6);
    REQUIRE (step (8) == 10);

    // Move it to the downbeat: the old spot is cleared.
    view.moveRegion (4 * T16, 0);
    REQUIRE (step (1) == 6);
    REQUIRE (step (4) == 10);
    REQUIRE (step (5) == 0);

    // Moves clamp at the end of the bar.
    view.moveRegion (0, 15 * T16);
    REQUIRE (step (13) == 6);
    REQUIRE (step (16) == 10);

    // Pull the left edge in.
    view.resizeRegion (12 * T16, 14 * T16, 16 * T16);
    REQUIRE (step (13) == 0);
    REQUIRE (step (15) == 6);
    REQUIRE (step (16) == 10);

    // Draw across a region: it is overwritten.
    view.drawRegion (2, 13 * T16, 16 * T16);
    REQUIRE (step (14) == 2);
    REQUIRE (step (16) == 10);

    view.removeRegion (15 * T16);
    for (int i = 1; i <= 16; ++i)
        REQUIRE (step (i) == 0);
}

TEST_CASE ("timeline gestures in Song mode write the song grid", "[host][ui][timeline][song]")
{
    Harness h;
    GlitchTimeline view (h.proc);
    h.setParam ("seq_mode", 1.0f);
    REQUIRE (view.isSongMode());

    // Bar 2, beat 3: a crusher dropped there and stretched across the bar line.
    view.dropEffect (6, (16 + 8) * T16);
    view.resizeRegion (24 * T16, 24 * T16, 36 * T16);
    REQUIRE (h.proc.getSongCell (24) == 6);
    for (int c = 25; c < 36; ++c)
        REQUIRE (h.proc.getSongCell (c) == 10);
    REQUIRE (h.proc.getSongCell (36) == 0);
    REQUIRE (h.proc.getSongCell (8) == 0); // bar 1 untouched: nothing repeats

    // The loop pattern is a separate thing and stays as it was.
    REQUIRE (h.step (10) == 6); // the demo pattern

    view.removeRegion (30 * T16);
    for (int c = 0; c < 64; ++c)
        REQUIRE (h.proc.getSongCell (c) == 0);
}

TEST_CASE ("timeline gestures snap to the chosen grid and stop at effect limits", "[host][ui][timeline]")
{
    Harness h;
    GlitchTimeline view (h.proc);
    h.setParam ("seq_mode", 1.0f);

    // 1/32: a chip dropped mid-16th lands on the 32nd it hits.
    view.setSnap (glitch::Snap::thirtySecond);
    REQUIRE (h.proc.getTimelineSnap() == glitch::Snap::thirtySecond);
    view.dropEffect (6, 3 * T16 + 150);
    REQUIRE (h.proc.getSongRegions().front() == glitch::Region { 3 * T16 + 120, 120, 6, false });

    // Triplets: drawn across three triplet 16ths, two 16ths long.
    view.setSnap (glitch::Snap::sixteenthTriplet);
    view.drawRegion (7, 8 * T16, 8 * T16 + 3 * 160);
    REQUIRE (h.proc.getSongRegions().back() == glitch::Region { 8 * T16, 2 * T16, 7, false });

    // The reverser can't be stretched past what it can play back (at 120 BPM
    // 15 s = 120 16ths).
    const auto most = h.proc.getMaxRegionTicks (5);
    REQUIRE (most == 120 * T16);
    REQUIRE (h.proc.getMaxRegionTicks (7) == 0);
    REQUIRE (h.proc.getMaxRegionTicks (9) == most);
    view.drawRegion (5, 64 * T16, 65 * T16);
    view.resizeRegion (64 * T16, 64 * T16, 200 * T16);
    REQUIRE (h.proc.getSongRegions().back().length == most);
}

TEST_CASE ("timeline gestures with snap Off place regions anywhere", "[host][ui][timeline]")
{
    Harness h;
    GlitchTimeline view (h.proc);
    h.setParam ("seq_mode", 1.0f);

    view.setSnap (glitch::Snap::off);
    REQUIRE (h.proc.getTimelineSnap() == glitch::Snap::off);
    REQUIRE (glitch::snapTicks (glitch::Snap::off) == 1);
    REQUIRE (juce::String (glitch::snapName (glitch::Snap::off)) == "Off");

    // A chip lands exactly where it's dropped, a 16th long.
    view.dropEffect (6, 3 * T16 + 37);
    REQUIRE (h.proc.getSongRegions().front() == glitch::Region { 3 * T16 + 37, T16, 6, false });

    // Moves and resizes keep any tick.
    view.moveRegion (3 * T16 + 37, 5 * T16 + 101);
    view.resizeRegion (5 * T16 + 101, 5 * T16 + 101, 7 * T16 + 13);
    REQUIRE (h.proc.getSongRegions().front() == glitch::Region { 5 * T16 + 101, 2 * T16 - 88, 6, false });

    // The setting is saved with the session.
    juce::MemoryBlock state;
    h.proc.getStateInformation (state);
    Harness h2;
    h2.proc.setStateInformation (state.getData(), (int) state.getSize());
    REQUIRE (h2.proc.getTimelineSnap() == glitch::Snap::off);

    // A length that isn't a note value reads as time only.
    REQUIRE (timeline::lengthLabel (2 * T16 - 88, 120.0) == "204 ms");
    REQUIRE (timeline::lengthLabel (T16, 120.0) == "1/16" + juce::String::fromUTF8 (" \xc2\xb7 ") + "125 ms");
}

TEST_CASE ("song mode: a placed effect plays in its own bar only", "[host][song]")
{
    Harness h;
    h.setParam ("seq_mode", 1.0f);
    std::vector<int> bar1 (16, 10);
    bar1[0] = 7; // gater across all of bar 1
    h.proc.writeSongCells (0, bar1);
    h.playhead.playing = true; // 120 BPM: one bar = 2 s

    std::vector<float> in1;
    auto out1 = h.run (1.9, &in1);
    REQUIRE (maxDiff (out1, in1) > 0.05f); // bar 1 is chopped

    h.run (0.5); // into bar 2, past crossfades
    std::vector<float> in2;
    auto out2 = h.run (1.2, &in2);
    REQUIRE (maxDiff (out2, in2) < 0.2f); // bar 2 is empty: dry, not a repeat
    REQUIRE (h.proc.getCurrentStep() >= 16); // the playhead reports song 16ths
}

TEST_CASE ("song mode: playback starting inside a region engages it at once", "[host][song]")
{
    Harness h;
    h.setParam ("seq_mode", 1.0f);
    std::vector<int> bar1 (16, 10);
    bar1[0] = 7;
    h.proc.writeSongCells (0, bar1);
    h.playhead.playing = true;
    h.playhead.ppq = 2.0; // beat 3: inside the gater's span, on a Tie

    std::vector<float> in;
    auto out = h.run (0.4, &in);
    REQUIRE (maxDiff (out, in) > 0.05f);
}

TEST_CASE ("song mode: MIDI notes don't switch pattern banks", "[host][song][midi]")
{
    Harness h;
    h.setParam ("seq_mode", 1.0f);
    h.playhead.playing = true;
    h.midi.addEvent (juce::MidiMessage::noteOn (1, 37, (juce::uint8) 100), 0);
    h.run (0.05);
    pumpMessages();
    REQUIRE (h.proc.getActivePattern() == 0);
}

TEST_CASE ("song mode: the grid and song length survive a save/load round-trip", "[host][song][state]")
{
    juce::MemoryBlock blob;
    {
        Harness h;
        h.setParam ("seq_mode", 1.0f);
        h.proc.writeSongCells (100, { 5, 10, 10, 0, 3 });
        h.proc.setSongBars (48);
        h.proc.getStateInformation (blob);
    }

    Harness h2;
    h2.proc.setStateInformation (blob.getData(), (int) blob.getSize());
    REQUIRE (h2.proc.isSongMode());
    REQUIRE (h2.proc.getSongBars() == 48);
    REQUIRE (h2.proc.getSongCell (100) == 5);
    REQUIRE (h2.proc.getSongCell (102) == 10);
    REQUIRE (h2.proc.getSongCell (103) == 0);
    REQUIRE (h2.proc.getSongCell (104) == 3);
    REQUIRE (h2.proc.getSongCell (99) == 0);
}

TEST_CASE ("song mode: past the song limit plays dry without trouble", "[host][song]")
{
    Harness h;
    h.setParam ("seq_mode", 1.0f);
    const int lastBar = OpenGlitchAudioProcessor::songCells / 16 - 1;
    std::vector<int> bar (16, 10);
    bar[0] = 7; // gater across the very last bar Song mode can hold
    h.proc.writeSongCells (lastBar * 16, bar);
    h.playhead.playing = true;
    h.playhead.ppq = (double) OpenGlitchAudioProcessor::songCells / 4.0 - 1.0; // its last beat

    std::vector<float> in1;
    auto out1 = h.run (0.4, &in1);
    REQUIRE (maxDiff (out1, in1) > 0.05f); // the last bar still glitches

    h.run (0.5); // across the limit, past crossfades
    std::vector<float> in2;
    auto out2 = h.run (1.0, &in2);
    REQUIRE (allFinite (out2));
    REQUIRE (maxDiff (out2, in2) < 0.2f); // then dry
    REQUIRE (h.proc.getCurrentStep() >= OpenGlitchAudioProcessor::songCells);
}

TEST_CASE ("state: song and view settings are saved once and reload cleanly", "[host][song][state]")
{
    juce::MemoryBlock first, second;
    {
        Harness h;
        h.proc.writeSongCells (32, { 3, 10, 0, 7 });
        h.proc.setTimelineZoom (4);
        h.proc.setTimelineFollow (false);
        h.proc.setTimelineScroll (12);
        h.proc.getStateInformation (first);
    }

    Harness h2;
    h2.proc.setStateInformation (first.getData(), (int) first.getSize());
    REQUIRE (h2.proc.getTimelineZoom() == 4);
    REQUIRE_FALSE (h2.proc.getTimelineFollow());
    REQUIRE (h2.proc.getTimelineScroll() == 12);
    REQUIRE (h2.proc.getSongCell (32) == 3);
    REQUIRE (h2.proc.getSongCell (35) == 7);

    // Saving again must not stack a second copy of the song next to the first.
    h2.proc.getStateInformation (second);
    auto xml = juce::AudioProcessor::getXmlFromBinary (second.getData(), (int) second.getSize());
    REQUIRE (xml != nullptr);
    int songNodes = 0;
    for (auto* child : xml->getChildIterator())
        if (child->hasTagName ("SONG"))
            ++songNodes;
    REQUIRE (songNodes == 1);
}

TEST_CASE ("state: a host saving on another thread while the editor writes is safe", "[host][song][state]")
{
    Harness h;
    std::atomic<bool> done { false };
    std::thread saver ([&]
    {
        while (! done.load())
        {
            juce::MemoryBlock blob;
            h.proc.getStateInformation (blob); // an autosave mid-edit
        }
    });

    for (int i = 0; i < 500; ++i)
    {
        h.proc.writeSongCells ((i % 64) * 16, std::vector<int> (16, i % 10));
        h.proc.setTimelineScroll (i % 50);
        h.proc.randomizeActivePattern(); // writes the pattern banks
    }
    done = true;
    saver.join();

    juce::MemoryBlock blob;
    h.proc.getStateInformation (blob);
    Harness h2;
    h2.proc.setStateInformation (blob.getData(), (int) blob.getSize());
    REQUIRE (h2.proc.getSongCell (63 * 16) == 447 % 10); // bar 63's last write was i = 447
}

TEST_CASE ("loop mode: a two-bar pattern plays its second bar", "[host][pattern]")
{
    Harness h;
    std::vector<int> cells (32, 0);
    cells[16] = 7;
    std::fill (cells.begin() + 17, cells.end(), 10);
    h.proc.setLoopCells (cells);
    h.setParam ("seq_length", 32.0f);
    pumpMessages();
    h.playhead.playing = true;

    h.run (0.3);
    std::vector<float> in1;
    auto out1 = h.run (1.5, &in1);
    REQUIRE (maxDiff (out1, in1) < 0.2f); // bar 1 is empty

    h.run (0.3);
    std::vector<float> in2;
    auto out2 = h.run (1.5, &in2);
    REQUIRE (maxDiff (out2, in2) > 0.05f); // bar 2 holds the gater
    REQUIRE (h.proc.getCurrentStep() >= 16);
    REQUIRE (h.proc.getCurrentStep() < 32);
}

TEST_CASE ("host: templates load factory patterns into the active slot", "[host][pattern]")
{
    Harness h;
    auto step = [&] (int i) { return h.step (i); };
    h.proc.loadTemplate (2); // halftime wreck
    REQUIRE (step (1) == 9);
    REQUIRE (step (2) == 10);
    REQUIRE (step (5) == 1);
    REQUIRE (step (13) == 5);
    h.proc.loadTemplate (0); // stutter
    REQUIRE (step (1) == 3);
    REQUIRE (step (14) == 10);
}

TEST_CASE ("host: LFO on crush rate audibly animates the crusher", "[host][lfo]")
{
    auto runCrusher = [] (float lfoDepth)
    {
        Harness h;
        h.playhead.playing = true;
        h.setAllSteps (6.0f); // crusher everywhere
        h.setParam ("lfo1_target", (float) lfo::crushFreq);
        h.setParam ("lfo1_rate", 2.0f); // 1/4
        h.setParam ("lfo1_depth", lfoDepth);
        h.run (0.3);
        return h.run (1.5);
    };

    auto still = runCrusher (0.0f);
    auto swept = runCrusher (1.0f);
    REQUIRE (allFinite (swept));
    REQUIRE (maxDiff (swept, still) > 0.05f);
}

TEST_CASE ("host: the delay rings once more after its region, and the host knows", "[host][fx]")
{
    Harness h;
    REQUIRE (h.proc.getTailLengthSeconds() > 0.75); // 1/4D at 120 BPM
    auto cells = std::vector<int> (16, 0);
    cells[0] = 8;
    h.proc.setLoopCells (cells);
    h.setParam ("g2_delay_feedback", 0.95f);
    h.playhead.playing = true;
    h.run (0.13); // the 1/16 region
    std::vector<float> in;
    const auto tail = h.run (0.1, &in);
    REQUIRE (maxDiff (tail, in) > 0.1f);
    h.run (0.05);
    const auto after = h.run (0.5, &in);
    REQUIRE (maxDiff (after, in) < 0.001f);
}

TEST_CASE ("lfo targets: every knob of the finished effects and the master section has one", "[host][lfo]")
{
    Harness h;
    const auto& targets = OpenGlitchAudioProcessor::lfoTargets();
    REQUIRE ((int) targets.size() == lfo::numTargets);
    std::set<juce::String> params, names;
    for (const auto& t : targets)
    {
        INFO (t.name);
        REQUIRE (names.insert (t.name).second); // the menu tells them apart by name
        if (t.param.isNotEmpty())
        {
            REQUIRE (h.proc.apvts.getParameter (t.param) != nullptr);
            REQUIRE (params.insert (t.param).second);
        }
    }
    // Switches rather than knobs.
    const std::set<juce::String> without { "g2_tape_mode", "g2_retrig_link", "g2_rev_bounce", "g2_lofi_type", "g2_str_keep_pitch" };
    for (auto* p : h.proc.getParameters())
    {
        const auto id = dynamic_cast<juce::AudioProcessorParameterWithID*> (p)->paramID;
        const bool effectKnob = id.startsWith ("g2_") && without.count (id) == 0;
        const bool floatKnob = dynamic_cast<juce::AudioParameterFloat*> (p) != nullptr
                               && (id.startsWith ("master_") || (id.startsWith ("fx") && ! id.startsWith ("fx_")));
        INFO (id);
        if (effectKnob || floatKnob)
            REQUIRE (params.count (id) == 1);
    }
    // The enum and the list line up: the first and last of every section.
    for (const auto& [target, param] : std::initializer_list<std::pair<int, const char*>> {
             { lfo::chaos, "seq_chaos" }, { lfo::filterFreq, "master_lowpass" }, { lfo::volume, "master_volume" },
             { lfo::tapeDown, "g2_tape_down" }, { lfo::tapeOut, "fx1_post_freq" },
             { lfo::modFreq, "g2_mod_freq" }, { lfo::modRelease, "g2_mod_release" }, { lfo::modOut + lfo::outSweep, "fx2_sweep_amt" },
             { lfo::retrigInitial, "g2_retrig_start" }, { lfo::retrigPitch, "g2_retrig_pitch" }, { lfo::retrigOut, "fx3_post_freq" },
             { lfo::shuffleSize, "g2_shuf_size" }, { lfo::shuffleReverse, "g2_shuf_reverse" }, { lfo::shuffleOut, "fx4_post_freq" },
             { lfo::reverseLength, "g2_rev_length" }, { lfo::reverseOut, "fx5_post_freq" },
             { lfo::crushFreq, "g2_lofi_freq" }, { lfo::crushRelease, "g2_lofi_release" }, { lfo::crushOut, "fx6_post_freq" },
             { lfo::gateStep, "g2_gate_step" }, { lfo::gateDuty, "g2_gate_duty" }, { lfo::gateOut, "fx7_post_freq" },
             { lfo::delayTime, "g2_delay_time" }, { lfo::delayFeedback, "g2_delay_feedback" }, { lfo::delayOut + lfo::outGain, "fx8_gain" },
             { lfo::stretchSpeed, "g2_str_speed" }, { lfo::stretchRelease, "g2_str_release" }, { lfo::stretchOut + lfo::outSweep, "fx9_sweep_amt" } })
        REQUIRE (targets[(size_t) target].param == param);
}

TEST_CASE ("lfo targets: each one is heard, and only on its own effect", "[host][lfo]")
{
    const auto& targets = OpenGlitchAudioProcessor::lfoTargets();
    auto render = [] (int effect, int target, float depth, bool retriggered = false)
    {
        Harness h;
        h.playhead.playing = true;
        auto cells = std::vector<int> (16, OpenGlitchAudioProcessor::tieValue);
        cells[0] = effect;
        if (retriggered)
            std::fill (cells.begin(), cells.end(), effect);
        h.proc.setLoopCells (cells);
        h.setParam ("seq_seed", 3.0f);
        // Everything in use, so that every knob matters.
        const auto fx = "fx" + juce::String (effect) + "_";
        h.setParam (fx + "post_mode", 1.0f);
        h.setParam (fx + "sweep_shape", 3.0f);
        h.setParam (fx + "sweep_amt", 1.0f);
        h.setParam (fx + "mix", 0.7f);
        h.setParam ("master_drive", 4.0f);
        h.setParam ("master_drive_mix", 0.5f);
        h.setParam ("master_reso", 0.4f);
        h.setParam ("master_lowpass", 2000.0f);
        h.setParam ("master_filter_mix", 0.5f);
        h.setParam ("master_sweep_shape", 3.0f);
        h.setParam ("master_mix", 0.5f);
        h.setParam ("g2_tape_down", 6.0f);
        h.setParam ("g2_tape_up", 6.0f);
        h.setParam ("g2_tape_mode", 0.0f);
        h.setParam ("g2_mod_fm", 800.0f);
        h.setParam ("g2_mod_osc", 0.3f);
        h.setParam ("g2_retrig_link", 0.0f);
        h.setParam ("g2_retrig_end", 6.0f);
        h.setParam ("g2_retrig_decay", 0.5f);
        h.setParam ("g2_shuf_reverse", 0.5f);
        h.setParam ("g2_rev_length", 8.0f);
        h.setParam ("g2_lofi_fm", 3000.0f);
        h.setParam ("g2_str_gm", 20.0f);
        h.setParam ("lfo1_rate", 2.0f); // 1/4
        h.setParam ("lfo1_target", (float) target);
        h.setParam ("lfo1_depth", depth);
        auto out = h.run (1.9);
        REQUIRE (allFinite (out));
        return out;
    };
    std::vector<std::vector<float>> still;
    for (int effect = 1; effect <= 9; ++effect)
        still.push_back (render (effect, 0, 0.0f));
    for (int target = lfo::chaos; target < lfo::lfo1Rate; ++target)
    {
        INFO (targets[(size_t) target].name);
        int effect = 1; // the master section works on any
        for (int e = 1; e <= 9; ++e)
            if (targets[(size_t) target].menu == glitch::effectName (e))
                effect = e;
        if (target == lfo::chaos)
            continue; // picks other effects, at the next region
        if (target == lfo::stepEnv || target == lfo::smooth) // taken up at each region's start
        {
            REQUIRE (maxDiff (render (effect, target, 1.0f, true), render (effect, target, 0.0f, true)) > 0.003f);
            continue;
        }
        REQUIRE (maxDiff (render (effect, target, 1.0f), still[(size_t) effect - 1]) > 0.003f);
        if (target > lfo::volume)
            REQUIRE (maxDiff (render (effect % 9 + 1, target, 1.0f), still[(size_t) (effect % 9)]) < 1.0e-6f);
    }
}

TEST_CASE ("lfo targets: the menu groups them, and picking one sets the parameter", "[host][ui][lfo]")
{
    Harness h;
    LfoPanel panel (h.proc);
    std::vector<juce::ComboBox*> boxes;
    for (auto* child : panel.getChildren())
        if (auto* box = dynamic_cast<juce::ComboBox*> (child); box != nullptr && box->getItemText (0) == "Off")
            boxes.push_back (box);
    REQUIRE (boxes.size() == 2);
    REQUIRE (boxes[0]->getNumItems() == lfo::lfo1Rate);
    REQUIRE (boxes[1]->getNumItems() == lfo::numTargets);
    for (int target : { (int) lfo::delayTime, (int) lfo::tapeDown, (int) lfo::stretchOut })
    {
        boxes[0]->setSelectedId (target + 1, juce::sendNotificationSync);
        REQUIRE ((int) h.proc.apvts.getRawParameterValue ("lfo1_target")->load() == target);
        REQUIRE (boxes[0]->getText() == OpenGlitchAudioProcessor::lfoTargets()[(size_t) target].name);
    }
}

TEST_CASE ("host: filter sweeps and master volume are audible", "[host][sweep]")
{
    auto runWith = [] (std::initializer_list<std::pair<const char*, float>> params,
                       std::initializer_list<std::pair<int, int>> steps = {})
    {
        Harness h;
        h.playhead.playing = true;
        h.setAllSteps (0.0f);
        h.setSteps (steps);
        for (const auto& [id, v] : params)
            h.setParam (id, v);
        h.run (0.3);
        return h.run (1.5);
    };

    // Master sweep: cutoff dives -3 octaves at each step start, recovers.
    auto plain = runWith ({});
    auto swept = runWith ({ { "master_sweep_shape", 1.0f }, { "master_sweep_amt", -3.0f } });
    REQUIRE (allFinite (swept));
    REQUIRE (maxDiff (swept, plain) > 0.05f);

    // Per-effect sweep on the crusher's post filter.
    const std::initializer_list<std::pair<int, int>> crusherBeat { { 1, 6 }, { 2, 10 }, { 3, 10 }, { 4, 10 } };
    auto crusherStill = runWith ({ { "fx6_post_mode", 1.0f }, { "fx6_post_freq", 8000.0f } }, crusherBeat);
    auto crusherSwept = runWith ({ { "fx6_post_mode", 1.0f }, { "fx6_post_freq", 8000.0f },
                                   { "fx6_sweep_shape", 1.0f }, { "fx6_sweep_amt", -3.0f } }, crusherBeat);
    REQUIRE (maxDiff (crusherSwept, crusherStill) > 0.02f);

    // Master volume halves the output.
    std::vector<float> in;
    Harness h;
    h.playhead.playing = true;
    h.setAllSteps (0.0f);
    h.setParam ("master_volume", 0.5f);
    h.run (0.3);
    auto halved = h.run (1.0, &in);
    const float ratio = rms (halved) / rms (in);
    REQUIRE (ratio > 0.4f);
    REQUIRE (ratio < 0.6f);
}

// ---------------------------------------------------------------------------
// Standalone loop player (wrapperType_Undefined in tests counts as available,
// exactly like the standalone build; the hosted VST3 path never sees this).
// ---------------------------------------------------------------------------
TEST_CASE ("loop player: dropped file feeds the engine, loops and stops", "[loop]")
{
    Harness h (false); // standalone clock
    REQUIRE (h.proc.loopPlayerAvailable());
    h.setAllSteps (0.0f); // dry chain: output should be exactly the loop audio path

    // 0.25s of 330Hz sine at 44.1k — the 48k engine also exercises resampling.
    const auto file = juce::File::createTempFile (".wav");
    {
        juce::AudioBuffer<float> tone (2, 11025);
        for (int i = 0; i < tone.getNumSamples(); ++i)
        {
            const float s = 0.5f * std::sin (2.0f * juce::MathConstants<float>::pi
                                             * 330.0f * (float) i / 44100.0f);
            tone.setSample (0, i, s);
            tone.setSample (1, i, s);
        }
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (new juce::FileOutputStream (file));
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions()
                                                       .withSampleRate (44100.0)
                                                       .withNumChannels (2)
                                                       .withBitsPerSample (16));
        REQUIRE (writer != nullptr);
        REQUIRE (writer->writeFromAudioSampleBuffer (tone, 0, tone.getNumSamples()));
    }

    REQUIRE (h.proc.loadLoopFile (file) == juce::String());
    REQUIRE (h.proc.hasLoopFile());
    REQUIRE (h.proc.isLoopPlaying()); // loading auto-starts playback

    // Silence in, loop out: after ~1s the 0.25s file has wrapped four times
    // and the tail block still carries its energy.
    juce::AudioBuffer<float> silent (2, Harness::BLOCK);
    juce::MidiBuffer midi;
    std::vector<float> out;
    for (int b = 0; b < 94; ++b) // ~1s at 48k/512
    {
        silent.clear();
        h.proc.processBlock (silent, midi);
        for (int i = 0; i < Harness::BLOCK; ++i)
            out.push_back (silent.getSample (0, i));
    }
    REQUIRE (allFinite (out));
    REQUIRE (rms (out) > 0.2f);
    const std::vector<float> tail (out.end() - Harness::BLOCK, out.end());
    REQUIRE (rms (tail) > 0.2f);

    // Stopping the player returns the input path to silence.
    h.proc.setLoopPlaying (false);
    std::vector<float> quiet;
    for (int b = 0; b < 20; ++b)
    {
        silent.clear();
        h.proc.processBlock (silent, midi);
        if (b >= 10) // skip declick/envelope flush
            for (int i = 0; i < Harness::BLOCK; ++i)
                quiet.push_back (silent.getSample (0, i));
    }
    REQUIRE (rms (quiet) < 0.01f);

    file.deleteFile();
}

TEST_CASE ("loop player: unreadable file reports an error and keeps state", "[loop]")
{
    Harness h (false);
    const auto bogus = juce::File::createTempFile (".wav");
    bogus.replaceWithText ("not a wav");
    REQUIRE (h.proc.loadLoopFile (bogus).isNotEmpty());
    REQUIRE (! h.proc.hasLoopFile());
    REQUIRE (! h.proc.isLoopPlaying());
    bogus.deleteFile();
}

// ---------------------------------------------------------------------------
// Resizable editor: the scale factor is part of the plugin state.
// ---------------------------------------------------------------------------
TEST_CASE ("editor: scale factor round-trips through the state chunk", "[editor][state]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    juce::MemoryBlock chunk;
    {
        OpenGlitchAudioProcessor procA;
        std::unique_ptr<juce::AudioProcessorEditor> editor (procA.createEditor());
        REQUIRE (editor->getWidth() == 940); // defaults to 1.0x
        REQUIRE (editor->getHeight() == 700);
        editor->setSize (1410, 1050); // the user drags the corner to 1.5x
        procA.getStateInformation (chunk);
    }

    OpenGlitchAudioProcessor procB;
    procB.setStateInformation (chunk.getData(), (int) chunk.getSize());
    std::unique_ptr<juce::AudioProcessorEditor> editor (procB.createEditor());
    REQUIRE (editor->getWidth() == 1410);
    REQUIRE (editor->getHeight() == 1050);
}

// ---------------------------------------------------------------------------
// Regions: timing off the 16th grid, saved forms, and editing while playing
// ---------------------------------------------------------------------------
namespace
{
constexpr int tps = glitch::ticksPerSixteenth;
constexpr int framesPer16th = 6000; // 120 BPM at 48 kHz

// Song-mode render of the given regions; frames where it differs from the
// same render with no regions at all (the comparison cancels the dry chain).
struct RegionRender
{
    int firstDiff = -1, lastDiff = -1;
};

RegionRender renderRegions (const glitch::RegionList& regions, float swing = 0.0f, double seconds = 1.0)
{
    auto render = [&] (const glitch::RegionList& rs)
    {
        Harness h;
        h.setParam ("seq_seed", 7.0f);
        h.setParam ("seq_mode", 1.0f);
        h.setParam ("seq_swing", swing);
        h.proc.setSongRegions (rs);
        h.playhead.playing = true;
        return h.run (seconds);
    };
    const auto dry = render ({});
    const auto wet = render (regions);
    RegionRender r;
    for (size_t i = 0; i < wet.size(); ++i)
    {
        if (std::abs (wet[i] - dry[i]) > 1e-3f)
        {
            if (r.firstDiff < 0)
                r.firstDiff = (int) (i / 2);
            r.lastDiff = (int) (i / 2);
        }
    }
    return r;
}
} // namespace

TEST_CASE ("regions: an effect starting between 16ths starts on its own sample", "[host][regions]")
{
    // Crusher from 16th 4 vs from 16th 4.5: the same sound, half a 16th later.
    const auto onGrid = renderRegions ({ { 4 * tps, tps, 6, false } });
    const auto between = renderRegions ({ { 4 * tps + tps / 2, tps, 6, false } });
    REQUIRE (onGrid.firstDiff >= 4 * framesPer16th - 16);
    REQUIRE (onGrid.firstDiff <= 4 * framesPer16th + 64);
    REQUIRE (std::abs ((between.firstDiff - onGrid.firstDiff) - framesPer16th / 2) <= 16);
}

TEST_CASE ("regions: an effect ending between 16ths goes dry there", "[host][regions]")
{
    const auto full = renderRegions ({ { 4 * tps, tps, 6, false } });
    const auto half = renderRegions ({ { 4 * tps, tps / 2, 6, false } });
    REQUIRE (half.firstDiff == full.firstDiff);
    REQUIRE (std::abs ((full.lastDiff - half.lastDiff) - framesPer16th / 2) <= 16);
}

TEST_CASE ("regions: swing moves positions between 16ths in proportion", "[host][regions]")
{
    // Half way through an off-beat 16th: 50% swing puts it at 16th 1.75.
    const glitch::RegionList rs { { tps + tps / 2, tps / 4, 6, false } };
    const auto straight = renderRegions (rs, 0.0f);
    const auto swung = renderRegions (rs, 0.5f);
    const int expected = (int) std::lround ((glitch::swungPosition (1.5, 0.5) - 1.5) * framesPer16th);
    REQUIRE (expected == framesPer16th / 4);
    REQUIRE (std::abs ((swung.firstDiff - straight.firstDiff) - expected) <= 16);
}

TEST_CASE ("state: regions off the grid survive a save/load round-trip", "[host][state][regions]")
{
    const glitch::RegionList song { { 3 * tps + 80, 500, 4, false }, { 20 * tps, 9 * tps, 8, false } };
    const glitch::RegionList loop { { 0, 2 * tps, 2, true }, { 5 * tps + 120, tps, 7, false } };
    juce::MemoryBlock blob;
    {
        Harness h;
        h.proc.setSongRegions (song);
        h.proc.setLoopRegions (loop);
        h.proc.getStateInformation (blob);
    }
    Harness h2;
    h2.proc.setStateInformation (blob.getData(), (int) blob.getSize());
    REQUIRE (h2.proc.getSongRegions() == song);
    REQUIRE (h2.proc.getLoopRegions() == loop);
}

TEST_CASE ("dice: the fill roll leaves no dry gaps", "[host][dice]")
{
    Harness h;
    for (int seed : { 0, 3, 11, 42 })
    {
        h.setParam ("seq_seed", (float) seed);

        // Loop: every step of the pattern is covered, starting with the first.
        h.proc.setLoopRegions ({});
        h.proc.randomizeActivePattern (true);
        const auto cells = h.proc.getLoopCells();
        REQUIRE (glitch::isEffect (cells[0]));
        for (int c = 0; c < 16; ++c)
            REQUIRE (cells[(size_t) c] != 0);

        // Song: only the bars rolled are covered; the rest stays dry.
        h.proc.clearSongBars (0, 8);
        h.proc.randomizeSongBars (2, 4, true);
        for (int c = 0; c < 8 * 16; ++c)
            REQUIRE ((h.proc.getSongCell (c) != 0) == (c >= 2 * 16 && c < 6 * 16));
        REQUIRE (glitch::isEffect (h.proc.getSongCell (2 * 16)));
    }

    // The plain roll still leaves gaps.
    h.setParam ("seq_seed", 5.0f);
    h.proc.randomizeSongBars (0, 8);
    int dry = 0;
    for (int c = 0; c < 8 * 16; ++c)
        dry += h.proc.getSongCell (c) == 0 ? 1 : 0;
    REQUIRE (dry > 0);
}

// Counts the "session changed" notices the host would get.
struct DirtyCounter : juce::AudioProcessorListener
{
    int dirty = 0;
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& d) override
    {
        if (d.nonParameterStateChanged)
            ++dirty;
    }
};

// ---------------------------------------------------------------------------
// The effects and their controls
// ---------------------------------------------------------------------------
TEST_CASE ("effects: every one sounds as it comes", "[host][fx]")
{
    for (int effect = 1; effect <= 9; ++effect)
    {
        INFO ("effect " << effect);
        Harness h;
        h.setParam ("seq_seed", 3.0f);
        auto cells = std::vector<int> (16, OpenGlitchAudioProcessor::tieValue);
        cells[0] = effect;
        h.proc.setLoopCells (cells);
        h.playhead.playing = true;
        std::vector<float> in;
        const auto out = h.run (2.0, &in);
        REQUIRE (allFinite (out));
        REQUIRE (maxDiff (out, in) > 0.05f);
    }
}

TEST_CASE ("stretcher: KEEP PITCH is on to begin with, and grays out the grains when off", "[host][ui]")
{
    Harness h;
    EffectPanel panel (h.proc.apvts);
    auto child = [&] (const char* id) { return panel.findChildWithID (id); };
    auto* keep = dynamic_cast<juce::Button*> (child ("g2_str_keep_pitch"));
    auto* more = dynamic_cast<juce::Button*> (child ("moreControls"));
    REQUIRE (keep != nullptr);
    REQUIRE_FALSE (keep->isVisible());
    panel.setEffect (9);
    REQUIRE (keep->isVisible());
    REQUIRE (keep->getToggleState());
    for (auto* id : { "g2_str_speed", "g2_str_grain", "g2_str_smooth" })
        REQUIRE (child (id)->isVisible());
    for (auto* id : { "g2_str_gm", "g2_str_attack", "g2_str_release" })
        REQUIRE_FALSE (child (id)->isVisible());

    more->onClick();
    REQUIRE_FALSE (keep->isVisible());
    REQUIRE_FALSE (child ("g2_str_speed")->isVisible());
    for (auto* id : { "g2_str_gm", "g2_str_attack", "g2_str_release" })
        REQUIRE (child (id)->isVisible());
    REQUIRE_FALSE (child ("g2_str_attack")->isEnabled()); // GM is 0
    h.setParam ("g2_str_gm", 10.0f);
    REQUIRE (child ("g2_str_attack")->isEnabled());

    keep->setToggleState (false, juce::sendNotificationSync);
    REQUIRE (h.proc.apvts.getRawParameterValue ("g2_str_keep_pitch")->load() < 0.5f);
    for (auto* id : { "g2_str_grain", "g2_str_smooth", "g2_str_gm", "g2_str_attack", "g2_str_release" })
        REQUIRE_FALSE (child (id)->isEnabled());
    REQUIRE (child ("g2_str_speed")->isEnabled());
    keep->setToggleState (true, juce::sendNotificationSync);
    REQUIRE (child ("g2_str_release")->isEnabled());
}

TEST_CASE ("shuffler: playback starting on it doesn't replay the last take", "[host]")
{
    Harness h;
    h.setAllSteps (4.0f);
    h.setParam ("seq_seed", 4.0f);
    h.run (1.0); // stopped, with sound coming in
    h.playhead.playing = true;
    std::vector<float> in;
    const auto first = h.run (0.1, &in); // inside the first 1/16
    REQUIRE (maxDiff (first, in) < 0.02f);
}

TEST_CASE ("reverser: BOUNCE is off to begin with, and the button turns it on", "[host][ui]")
{
    Harness h;
    EffectPanel panel (h.proc.apvts);
    auto* bounce = dynamic_cast<juce::Button*> (panel.findChildWithID ("g2_rev_bounce"));
    REQUIRE (bounce != nullptr);
    panel.setEffect (4);
    REQUIRE_FALSE (bounce->isVisible());
    panel.setEffect (5);
    REQUIRE (bounce->isVisible());
    REQUIRE_FALSE (bounce->getToggleState());
    bounce->setToggleState (true, juce::sendNotificationSync);
    REQUIRE (h.proc.apvts.getRawParameterValue ("g2_rev_bounce")->load() > 0.5f);
}

TEST_CASE ("smooth: 1 ms to begin with and at least, and longer blends the regions", "[host][smooth]")
{
    Harness h;
    auto* p = h.proc.apvts.getParameter ("seq_smooth");
    REQUIRE (p != nullptr);
    REQUIRE (std::abs (h.proc.apvts.getRawParameterValue ("seq_smooth")->load() - 1.0f) < 1.0e-6f);
    REQUIRE (std::abs (p->convertFrom0to1 (0.0f) - 1.0f) < 1.0e-6f);
    auto render = [] (float ms)
    {
        Harness rig;
        rig.setAllSteps (0.0f);
        rig.setSteps ({ { 3, 6 }, { 4, 7 }, { 8, 5 } });
        if (ms > 0.0f)
            rig.setParam ("seq_smooth", ms);
        rig.playhead.playing = true;
        return rig.run (1.5);
    };
    const auto untouched = render (0.0f);
    REQUIRE (maxDiff (untouched, render (1.0f)) < 1.0e-6f);
    REQUIRE (maxDiff (untouched, render (30.0f)) > 0.05f);
}

TEST_CASE ("time knobs: smooth and in ms with Snap off, note to note otherwise", "[host][ui][snap]")
{
    Harness h;
    h.playhead.bpm = 120.0;
    h.run (0.05);
    EffectPanel panel (h.proc.apvts);
    auto refresh = [&] { panel.refreshLengths (h.proc.getTimelineSnap(), h.proc.getDisplayBpm()); };
    auto raw = [&] (const char* id) { return h.proc.apvts.getRawParameterValue (id)->load(); };
    auto slider = [&] (const char* id) { return dynamic_cast<juce::Slider*> (panel.findChildWithID (id)); };
    auto text = [&] (const char* id) { auto* s = slider (id); return s->getTextFromValue (s->getValue()); };
    refresh();
    auto* time = slider ("g2_delay_time");
    const double sixteenth = time->getValue();
    REQUIRE (text ("g2_delay_time") == "1/16");
    time->setValue (sixteenth + 0.3, juce::sendNotificationSync);
    REQUIRE (std::abs (time->getValue() - sixteenth) < 1.0e-6);
    REQUIRE (time->getInterval() > 0.5);
    const double longest = time->getMinimum(), shortest = time->getMaximum();

    h.proc.setTimelineSnap (glitch::Snap::off);
    refresh();
    REQUIRE (text ("g2_delay_time") == "125 ms");
    REQUIRE (text ("g2_tape_up") == "2000 ms");
    REQUIRE (text ("g2_rev_length") == "Region"); // follows the region, so there is no time to show
    REQUIRE (! (std::abs (time->getMinimum() - longest) > 0.0));
    REQUIRE (! (std::abs (time->getMaximum() - shortest) > 0.0));
    for (const char* id : { "g2_tape_up", "g2_retrig_start", "g2_retrig_end", "g2_shuf_size", "g2_gate_step", "g2_delay_time" })
    {
        INFO (id);
        REQUIRE (text (id).endsWith (" ms"));
        const double from = slider (id)->getValue();
        slider (id)->setValue (from + 0.3, juce::sendNotificationSync);
        REQUIRE (std::abs ((double) raw (id) - from - 0.3) < 1.0e-4);
    }
    REQUIRE (raw ("g2_retrig_link") < 0.5f); // FINAL moved on its own
    time->setValue (time->getValueFromText ("100 ms"), juce::sendNotificationSync);
    REQUIRE (text ("g2_delay_time") == "100 ms");
    REQUIRE (std::abs (time->getValueFromText ("0.1 s") - time->getValue()) < 1.0e-4);
    REQUIRE (std::abs (time->getValueFromText ("1/16") - sixteenth) < 1.0e-6);
    const float smooth = raw ("g2_delay_time");

    // It keeps its place in the beat, so the time shown follows the tempo.
    h.playhead.bpm = 60.0;
    h.run (0.05);
    refresh();
    REQUIRE (text ("g2_delay_time") == "200 ms");

    // Saved and loaded as it is.
    juce::MemoryBlock state;
    h.proc.getStateInformation (state);
    Harness other;
    other.proc.setStateInformation (state.getData(), (int) state.getSize());
    REQUIRE (std::abs (other.proc.apvts.getRawParameterValue ("g2_delay_time")->load() - smooth) < 1.0e-4f);

    // Snap on shows the nearest note; off again, nothing was lost.
    h.proc.setTimelineSnap (glitch::Snap::eighth);
    refresh();
    REQUIRE (text ("g2_delay_time").startsWith ("1/"));
    REQUIRE (std::abs (time->getValue() - std::round (time->getValue())) < 1.0e-6);
    h.proc.setTimelineSnap (glitch::Snap::off);
    refresh();
    REQUIRE (std::abs (time->getValue() - (double) smooth) < 1.0e-4);
}

TEST_CASE ("time knobs: a length between two notes is heard only with Snap off", "[host][snap]")
{
    auto render = [] (glitch::Snap snap, float move)
    {
        Harness h;
        h.proc.setTimelineSnap (glitch::Snap::off);
        h.setAllSteps (7.0f);
        h.setParam ("g2_gate_step", h.proc.apvts.getRawParameterValue ("g2_gate_step")->load() + move);
        h.proc.setTimelineSnap (snap);
        h.playhead.playing = true;
        return h.run (1.0);
    };
    const auto note = render (glitch::Snap::sixteenth, 0.0f);
    REQUIRE (maxDiff (note, render (glitch::Snap::off, 0.0f)) < 1.0e-6f);
    REQUIRE (maxDiff (note, render (glitch::Snap::sixteenth, 0.4f)) < 1.0e-6f);
    REQUIRE (maxDiff (note, render (glitch::Snap::off, 0.4f)) > 0.05f);
}

TEST_CASE ("retrigger: the link ties FINAL to INITIAL until FINAL moves", "[host][ui]")
{
    Harness h;
    EffectPanel panel (h.proc.apvts);
    auto value = [&] (const char* id) { return juce::roundToInt (h.proc.apvts.getRawParameterValue (id)->load()); };
    auto* link = dynamic_cast<juce::Button*> (panel.findChildWithID ("retrigLink"));
    REQUIRE (link != nullptr);
    REQUIRE (link->isVisible());
    const int initial = value ("g2_retrig_start");
    REQUIRE (value ("g2_retrig_link") == 1); // the default
    REQUIRE (link->getToggleState());
    REQUIRE (value ("g2_retrig_end") == initial);
    REQUIRE_FALSE (panel.findChildWithID ("g2_retrig_glide")->isEnabled());

    link->onClick(); // unlinked, FINAL is free
    h.setParam ("g2_retrig_end", (float) initial - 2.0f);
    REQUIRE (value ("g2_retrig_link") == 0);
    REQUIRE (value ("g2_retrig_start") == initial);
    REQUIRE (panel.findChildWithID ("g2_retrig_glide")->isEnabled());

    link->onClick(); // FINAL snaps to INITIAL
    REQUIRE (link->getToggleState());
    REQUIRE (value ("g2_retrig_start") == initial);
    REQUIRE (value ("g2_retrig_end") == initial);
    REQUIRE_FALSE (panel.findChildWithID ("g2_retrig_glide")->isEnabled());

    h.setParam ("g2_retrig_start", 5.0f); // they move together
    REQUIRE (value ("g2_retrig_end") == 5);
    REQUIRE (value ("g2_retrig_link") == 1);

    h.setParam ("seq_seed", 11.0f); // the dice keep the link
    h.proc.randomizeFxKnobs();
    REQUIRE (value ("g2_retrig_link") == 1);
    REQUIRE (value ("g2_retrig_end") == value ("g2_retrig_start"));

    h.setParam ("g2_retrig_start", 5.0f);
    h.setParam ("g2_retrig_end", 8.0f); // FINAL on its own breaks it
    REQUIRE (value ("g2_retrig_link") == 0);
    REQUIRE_FALSE (link->getToggleState());
    REQUIRE (value ("g2_retrig_start") == 5);
    REQUIRE (value ("g2_retrig_end") == 8);

    panel.setEffect (1);
    REQUIRE_FALSE (link->isVisible());
}

TEST_CASE ("retrigger: loading an unlinked session keeps both lengths, with the panel open", "[host][ui][state]")
{
    for (int start : { 5, 12 })
        for (int end : { 5, 8 })
        {
            Harness saved;
            saved.setParam ("g2_retrig_link", 0.0f);
            saved.setParam ("g2_retrig_start", (float) start);
            saved.setParam ("g2_retrig_end", (float) end);
            juce::MemoryBlock state;
            saved.proc.getStateInformation (state);

            Harness h; // starts linked
            EffectPanel panel (h.proc.apvts);
            h.proc.setStateInformation (state.getData(), (int) state.getSize());
            auto value = [&] (const char* id) { return juce::roundToInt (h.proc.apvts.getRawParameterValue (id)->load()); };
            REQUIRE (value ("g2_retrig_link") == 0);
            REQUIRE (value ("g2_retrig_start") == start);
            REQUIRE (value ("g2_retrig_end") == end);
        }
}

TEST_CASE ("retrigger: linked without an editor, automating INITIAL moves every repeat", "[host]")
{
    auto render = [] (bool linked)
    {
        Harness h;
        auto cells = std::vector<int> (16, OpenGlitchAudioProcessor::tieValue);
        cells[0] = 3;
        h.proc.setLoopCells (cells);
        const auto& notes = glitch2::retrigNotes();
        h.setParam ("g2_retrig_start", (float) glitch2::indexOf (notes, "1/32"));
        h.setParam ("g2_retrig_end", (float) glitch2::indexOf (notes, linked ? "1/8" : "1/32"));
        h.setParam ("g2_retrig_link", linked ? 1.0f : 0.0f);
        h.playhead.playing = true;
        return h.run (1.5);
    };
    REQUIRE (maxDiff (render (true), render (false)) < 1e-6f);
}

TEST_CASE ("retrigger: GLIDE starts at 100% and goes to 200%", "[host]")
{
    Harness h;
    auto* glide = h.proc.apvts.getParameter ("g2_retrig_glide");
    REQUIRE (std::abs (h.proc.apvts.getRawParameterValue ("g2_retrig_glide")->load() - 1.0f) < 1e-6f);
    REQUIRE (glide->getCurrentValueAsText() == "100 %");
    glide->setValueNotifyingHost (1.0f);
    REQUIRE (glide->getCurrentValueAsText() == "200 %");
}

TEST_CASE ("modulator: MORE swaps in the extra knobs and keeps FREQ and FREQ MOD", "[host][ui]")
{
    Harness h;
    EffectPanel panel (h.proc.apvts);
    auto visible = [&] (const char* id) { return panel.findChildWithID (id)->isVisible(); };
    auto* more = dynamic_cast<juce::Button*> (panel.findChildWithID ("moreControls"));
    REQUIRE (more != nullptr);
    REQUIRE_FALSE (more->isVisible()); // the panel opens on Retrigger

    panel.setEffect (2);
    REQUIRE (more->isVisible());
    for (bool showingMore : { false, true, false })
    {
        REQUIRE (visible ("g2_mod_freq"));
        REQUIRE (visible ("g2_mod_fm"));
        REQUIRE (visible ("g2_mod_depth") == ! showingMore);
        for (auto* id : { "g2_mod_osc", "g2_mod_spread", "g2_mod_attack", "g2_mod_release" })
            REQUIRE (visible (id) == showingMore);
        more->onClick();
    }
    panel.setEffect (3); // leaving the effect closes it
    panel.setEffect (2);
    REQUIRE (visible ("g2_mod_depth"));

    // Knobs that do nothing are grayed out.
    auto enabled = [&] (const char* id) { return panel.findChildWithID (id)->isEnabled(); };
    REQUIRE (enabled ("g2_mod_freq"));
    REQUIRE_FALSE (enabled ("g2_mod_attack"));
    h.setParam ("fx_mod_sync", 3.0f);
    h.setParam ("g2_mod_fm", -200.0f);
    REQUIRE_FALSE (enabled ("g2_mod_freq"));
    REQUIRE (enabled ("g2_mod_attack"));
    REQUIRE (enabled ("g2_mod_release"));
}

TEST_CASE ("crusher: FREQ and BITS up front, frequency modulation behind MORE", "[host][ui]")
{
    Harness h;
    EffectPanel panel (h.proc.apvts);
    auto visible = [&] (const char* id) { return panel.findChildWithID (id)->isVisible(); };
    auto enabled = [&] (const char* id) { return panel.findChildWithID (id)->isEnabled(); };
    auto* more = dynamic_cast<juce::Button*> (panel.findChildWithID ("moreControls"));
    panel.setEffect (6);
    REQUIRE (more->isVisible());
    for (bool showingMore : { false, true, false })
    {
        REQUIRE (visible ("g2_lofi_freq"));
        REQUIRE (visible ("g2_lofi_bits") == ! showingMore);
        for (auto* id : { "g2_lofi_fm", "g2_lofi_attack", "g2_lofi_release" })
            REQUIRE (visible (id) == showingMore);
        more->onClick();
    }
    REQUIRE_FALSE (enabled ("g2_lofi_attack"));
    h.setParam ("g2_lofi_fm", 3000.0f);
    REQUIRE (enabled ("g2_lofi_attack"));

    REQUIRE (juce::roundToInt (h.proc.apvts.getRawParameterValue ("g2_lofi_freq")->load()) == 4000);
    auto* bits = h.proc.apvts.getParameter ("g2_lofi_bits");
    REQUIRE (juce::roundToInt (bits->convertFrom0to1 (0.0f)) == 1);
    REQUIRE (juce::roundToInt (bits->convertFrom0to1 (bits->getDefaultValue())) == 8);
    REQUIRE (juce::roundToInt (bits->convertFrom0to1 (1.0f)) == 16);
}

TEST_CASE ("modulator: SYNC follows the tempo and the meter, loudest on the beat", "[host][modulator]")
{
    // The gain the ring modulator applies, against the cosine it should be.
    auto worstError = [] (float sync, double bpm, double cyclesPerQuarter, int numerator)
    {
        Harness h;
        h.playhead.bpm = bpm;
        h.playhead.meterNumerator = numerator;
        h.playhead.meterDenominator = 4;
        h.setParam ("fx_mod_sync", sync);
        auto cells = std::vector<int> (16, OpenGlitchAudioProcessor::tieValue);
        cells[0] = 2;
        h.proc.setLoopCells (cells);
        h.playhead.playing = true;
        std::vector<float> in;
        const auto out = h.run (1.4, &in);
        float worst = 0.0f;
        for (size_t i = 2 * 4800; i < out.size(); ++i)
        {
            const double quarters = (double) (i / 2) / Harness::SR * bpm / 60.0;
            const double gain = std::cos (2.0 * juce::MathConstants<double>::pi * cyclesPerQuarter * quarters);
            worst = std::max (worst, std::abs (out[i] - in[i] * (float) gain));
        }
        return worst;
    };
    REQUIRE (worstError (1.0f, 120.0, 4.0, 4) < 0.02f);   // 1/16
    REQUIRE (worstError (3.0f, 97.0, 1.0, 4) < 0.02f);    // 1/4
    REQUIRE (worstError (5.0f, 120.0, 0.25, 4) < 0.02f);  // a bar: 0.5 Hz
    REQUIRE (worstError (5.0f, 120.0, 1.0 / 3.0, 3) < 0.02f);
}

TEST_CASE ("tapestop: SPEED UP is grayed out only in Stop mode", "[host][ui]")
{
    Harness h;
    EffectPanel panel (h.proc.apvts);
    auto* speedUp = panel.findChildWithID ("g2_tape_up");
    auto* slowDown = panel.findChildWithID ("g2_tape_down");
    REQUIRE (speedUp != nullptr);
    REQUIRE (slowDown != nullptr);
    REQUIRE_FALSE (speedUp->isEnabled()); // Stop is the default
    for (int mode : { 0, 1, 2, 3, 1 })
    {
        INFO ("mode " << mode);
        h.setParam ("g2_tape_mode", (float) mode);
        REQUIRE (speedUp->isEnabled() == (mode != 1));
        REQUIRE (slowDown->isEnabled());
    }
}

TEST_CASE ("chaos: plays effects on an empty grid, the same ones for the same seed", "[host][seq]")
{
    auto render = [] (float seed, float chaos)
    {
        Harness h;
        h.setAllSteps (0.0f);
        h.setParam ("seq_seed", seed);
        h.setParam ("seq_chaos", chaos);
        h.playhead.playing = true;
        return h.run (2.0);
    };
    const auto a = render (5.0f, 1.0f);
    REQUIRE (maxDiff (a, render (5.0f, 0.0f)) > 0.05f);
    REQUIRE (maxDiff (a, render (5.0f, 1.0f)) < 1.0e-6f);
    REQUIRE (maxDiff (a, render (6.0f, 1.0f)) > 0.01f);
}

TEST_CASE ("state: the effects' knobs are saved", "[host][state]")
{
    Harness h, other;
    h.setParam ("g2_retrig_decay", 0.4f);
    h.setParam ("g2_str_keep_pitch", 0.0f);
    juce::MemoryBlock state;
    h.proc.getStateInformation (state);
    other.proc.setStateInformation (state.getData(), (int) state.getSize());
    REQUIRE (std::abs (other.proc.apvts.getRawParameterValue ("g2_retrig_decay")->load() - 0.4f) < 0.001f);
    REQUIRE (other.proc.apvts.getRawParameterValue ("g2_str_keep_pitch")->load() < 0.5f);
}

TEST_CASE ("undo: an edit undoes and redoes, and tells the host", "[host][undo]")
{
    Harness h;
    DirtyCounter counter;
    h.proc.addListener (&counter);
    h.setParam ("seq_mode", 1.0f); // Song
    REQUIRE_FALSE (h.proc.canUndo());

    const glitch::RegionList a { { 0, 4 * tps, 3, false } };
    const glitch::RegionList b { { 0, 4 * tps, 3, false }, { 8 * tps, tps, 5, false } };
    h.proc.setSongRegions (a);
    h.proc.setSongRegions (b);
    REQUIRE (counter.dirty == 2);
    h.proc.setSongRegions (b); // no change: no step, no notice
    REQUIRE (counter.dirty == 2);

    h.proc.undo();
    REQUIRE (h.proc.getSongRegions() == a);
    REQUIRE (h.proc.canRedo());
    h.proc.undo();
    REQUIRE (h.proc.getSongRegions().empty());
    REQUIRE_FALSE (h.proc.canUndo());
    h.proc.undo(); // nothing left: harmless
    h.proc.redo();
    h.proc.redo();
    REQUIRE (h.proc.getSongRegions() == b);
    REQUIRE_FALSE (h.proc.canRedo());
    REQUIRE (counter.dirty == 6);

    // A new edit after an undo drops the redo branch.
    h.proc.undo();
    h.proc.setSongRegions ({ { 2 * tps, tps, 9, false } });
    REQUIRE_FALSE (h.proc.canRedo());
    h.proc.removeListener (&counter);
}

TEST_CASE ("undo: a drag is one step, DICE and CLEAR one each", "[host][undo]")
{
    Harness h;
    h.setParam ("seq_mode", 1.0f);
    const auto start = h.proc.getSongRegions();

    h.proc.beginUndoGesture();
    for (int i = 1; i <= 10; ++i)
        h.proc.setSongRegions ({ { 0, i * tps, 4, false } });
    REQUIRE_FALSE (h.proc.canUndo()); // nothing recorded mid-drag
    h.proc.endUndoGesture();
    const auto dragged = h.proc.getSongRegions();

    h.proc.randomizeSongBars (0, 2);
    h.proc.clearSongBars (0, 2);
    REQUIRE (h.proc.getSongRegions().empty());

    h.proc.undo(); // CLEAR
    REQUIRE_FALSE (h.proc.getSongRegions().empty());
    h.proc.undo(); // DICE
    REQUIRE (h.proc.getSongRegions() == dragged);
    h.proc.undo(); // the whole drag
    REQUIRE (h.proc.getSongRegions() == start);
    REQUIRE_FALSE (h.proc.canUndo());

    // A gesture that changes nothing records nothing.
    h.proc.beginUndoGesture();
    h.proc.endUndoGesture();
    REQUIRE_FALSE (h.proc.canUndo());
}

TEST_CASE ("undo: history keeps the last 50 steps", "[host][undo]")
{
    Harness h;
    h.setParam ("seq_mode", 1.0f);
    for (int i = 1; i <= 60; ++i)
        h.proc.setSongRegions ({ { 0, i * 10, 1, false } });
    int undone = 0;
    while (h.proc.canUndo())
    {
        h.proc.undo();
        ++undone;
    }
    REQUIRE (undone == OpenGlitchAudioProcessor::maxUndoSteps);
    REQUIRE (h.proc.getSongRegions() == glitch::RegionList { { 0, 100, 1, false } }); // step 10
}

TEST_CASE ("undo: loading a state clears the history", "[host][undo][state]")
{
    Harness h;
    h.proc.setLoopRegions ({ { 0, tps, 2, false } });
    juce::MemoryBlock blob;
    h.proc.getStateInformation (blob);
    h.proc.setLoopRegions ({ { 0, 2 * tps, 6, false } });
    h.proc.undo();
    REQUIRE (h.proc.canRedo());
    h.proc.setStateInformation (blob.getData(), (int) blob.getSize());
    REQUIRE_FALSE (h.proc.canUndo());
    REQUIRE_FALSE (h.proc.canRedo());
}

TEST_CASE ("undo: an edit to another bank or mode brings it back on screen", "[host][undo][pattern]")
{
    Harness h;
    const auto bankA = h.proc.getLoopRegions();
    h.proc.setLoopRegions ({ { 0, 3 * tps, 7, false } }); // bank A edit
    h.proc.copyActivePatternTo (2);                         // bank C gets A's list
    pumpMessages();
    REQUIRE (h.proc.getActivePattern() == 2);
    h.setParam ("pattern_select", 0.0f);                    // back to bank A
    pumpMessages();
    REQUIRE (h.proc.getActivePattern() == 0);

    h.proc.undo(); // the copy into C: switches to C, which is empty again
    REQUIRE (h.proc.getActivePattern() == 2);
    REQUIRE (h.proc.getLoopRegions().empty());
    pumpMessages();
    REQUIRE (h.proc.getActivePattern() == 2); // the async update agrees

    h.setParam ("seq_mode", 1.0f); // Song
    h.proc.undo(); // the bank A edit: back to Loop mode and bank A
    REQUIRE_FALSE (h.proc.isSongMode());
    REQUIRE (h.proc.getActivePattern() == 0);
    REQUIRE (h.proc.getLoopRegions() == bankA);

    h.proc.redo();
    REQUIRE (h.proc.getLoopRegions() == glitch::RegionList { { 0, 3 * tps, 7, false } });
}

TEST_CASE ("regions: editing while the audio thread plays is safe", "[host][regions]")
{
    Harness h;
    h.setParam ("seq_seed", 7.0f);
    h.playhead.playing = true;
    std::atomic<bool> done { false };
    std::vector<float> out;
    std::thread audio ([&]
    {
        std::vector<float> o, in;
        while (! done.load())
        {
            o.clear();
            in.clear();
            h.processOne (Harness::BLOCK, o, in);
        }
        out = o;
    });

    juce::Random rng (11);
    for (int i = 0; i < 3000; ++i)
    {
        glitch::RegionList rs;
        for (int k = 0, t = 0; k < 40; ++k)
        {
            t += rng.nextInt ({ 1, 3 * tps });
            const int length = rng.nextInt ({ 1, 4 * tps });
            rs.push_back ({ t, length, (std::int8_t) rng.nextInt ({ 1, 10 }), false });
            t += length;
        }
        if (i % 2 == 0)
            h.proc.setSongRegions (rs);
        else
            h.proc.setLoopRegions (rs);
        if (i % 500 == 0)
            h.proc.writeSongCells (0, std::vector<int> (64, 3));
    }
    done = true;
    audio.join();
    REQUIRE (allFinite (out));
}

// ---------------------------------------------------------------------------
// Phase-1 parity: fixed scenarios rendered through the whole processor. Run
// with OPENGLITCH_PARITY_WRITE=<dir> on the reference build to record them,
// and with OPENGLITCH_PARITY_DIR=<dir> afterwards to compare. Hidden ([.]),
// so normal runs skip it.
// ---------------------------------------------------------------------------
namespace
{
void parityLoopCells (Harness& h, const std::vector<int>& cells)
{
    h.proc.setLoopCells (cells);
}

struct ParityScenario
{
    const char* name;
    std::function<void (Harness&)> setup;
    std::function<void (Harness&, int block)> perBlock; // may be empty
    double seconds;
};

std::vector<ParityScenario> parityScenarios()
{
    const std::vector<int> allFx { 1, 10, 10, 0, 2, 10, 3, 0, 4, 10, 5, 10, 10, 6, 7, 8,
                                   9, 10, 0, 0, 3, 3, 10, 0, 6, 10, 10, 10, 0, 1, 10, 0 };
    const std::vector<int> wrap { 10, 10, 0, 3, 0, 7, 10, 0, 0, 6, 0, 4, 0, 0, 5, 10 };
    std::vector<int> song ((size_t) 64, 0);
    for (int i : { 2, 3, 4, 5, 6, 7 })  song[(size_t) i] = i == 2 ? 3 : 10;   // retrigger over beat 1-2
    for (int i : { 14, 15, 16, 17, 18 }) song[(size_t) i] = i == 14 ? 5 : 10; // reverse across bar 1|2
    song[24] = 7; song[25] = 10; song[30] = 1; song[31] = 10; song[32] = 10;
    song[40] = 9; song[41] = 10; song[42] = 10; song[43] = 10; song[50] = 6; song[60] = 8;

    auto base = [] (Harness& h)
    {
        for (int n = 1; n <= 9; ++n)
            h.setParam ("fx" + juce::String (n) + "_post_freq", 2000.0f);
        // This guards the patch, so the effects in front of it leave the input alone.
        for (int n = 1; n <= 9; ++n)
            h.setParam ("fx" + juce::String (n) + "_mix", 0.0f);
        h.setParam ("seq_seed", 7.0f);
        h.playhead.playing = true;
    };

    return {
        { "loop_demo", [=] (Harness& h) { base (h); }, {}, 4.0 },
        { "loop_allfx_32", [=] (Harness& h) { base (h); parityLoopCells (h, allFx); h.setParam ("seq_length", 32.0f); }, {}, 6.0 },
        { "loop_wrap_swing", [=] (Harness& h) { base (h); parityLoopCells (h, wrap); h.setParam ("seq_swing", 0.3f); }, {}, 5.0 },
        { "loop_len7_swing_97bpm", [=] (Harness& h) { base (h); parityLoopCells (h, allFx); h.setParam ("seq_length", 7.0f);
                                                      h.setParam ("seq_swing", 0.45f); h.playhead.bpm = 97.0; }, {}, 5.0 },
        { "loop_relocate", [=] (Harness& h) { base (h); parityLoopCells (h, allFx); h.setParam ("seq_length", 32.0f); },
          [] (Harness& h, int block) { if (block == 90) h.playhead.ppq = 5.37; if (block == 200) h.playhead.ppq = 0.6; }, 5.0 },
        { "loop_sweep_post", [=] (Harness& h) { base (h); parityLoopCells (h, allFx); h.setParam ("seq_length", 32.0f);
                                                h.setParam ("fx3_sweep_shape", 3.0f); h.setParam ("fx5_post_mode", 1.0f);
                                                h.setParam ("fx5_sweep_shape", 1.0f); h.setParam ("master_sweep_shape", 4.0f); }, {}, 5.0 },
        { "song_swing", [=] (Harness& h) { base (h); h.setParam ("seq_mode", 1.0f); h.proc.writeSongCells (0, song);
                                           h.setParam ("seq_swing", 0.2f); }, {}, 9.0 },
        { "song_resume_inside", [=] (Harness& h) { base (h); h.setParam ("seq_mode", 1.0f); h.proc.writeSongCells (0, song);
                                                   h.playhead.ppq = 3.62; }, {}, 4.0 },
        { "song_stop_start", [=] (Harness& h) { base (h); h.setParam ("seq_mode", 1.0f); h.proc.writeSongCells (0, song); },
          [] (Harness& h, int block) { if (block == 80) h.playhead.playing = false;
                                       if (block == 120) { h.playhead.playing = true; h.playhead.ppq = 10.2; } }, 5.0 },
        { "mode_switch", [=] (Harness& h) { base (h); parityLoopCells (h, allFx); h.setParam ("seq_length", 32.0f);
                                            h.proc.writeSongCells (0, song); },
          [] (Harness& h, int block) { if (block == 150) h.setParam ("seq_mode", 1.0f); if (block == 300) h.setParam ("seq_mode", 0.0f); }, 6.0 },
    };
}

std::vector<float> renderParity (const ParityScenario& sc)
{
    Harness h;
    sc.setup (h);
    std::vector<float> out, in;
    const int blocks = (int) (sc.seconds * Harness::SR / Harness::BLOCK);
    for (int b = 0; b < blocks; ++b)
    {
        if (sc.perBlock)
            sc.perBlock (h, b);
        h.processOne (Harness::BLOCK, out, in);
    }
    return out;
}
} // namespace

TEST_CASE ("parity: phase-1 reference scenarios", "[.parity]")
{
    const auto writeDir = juce::SystemStats::getEnvironmentVariable ("OPENGLITCH_PARITY_WRITE", {});
    const auto readDir = juce::SystemStats::getEnvironmentVariable ("OPENGLITCH_PARITY_DIR", {});
    REQUIRE ((writeDir.isNotEmpty() || readDir.isNotEmpty()));

    for (const auto& sc : parityScenarios())
    {
        INFO (sc.name);
        const auto out = renderParity (sc);
        REQUIRE (allFinite (out));
        if (writeDir.isNotEmpty())
        {
            juce::File f = juce::File (writeDir).getChildFile (juce::String (sc.name) + ".f32");
            f.getParentDirectory().createDirectory();
            REQUIRE (f.replaceWithData (out.data(), out.size() * sizeof (float)));
            continue;
        }
        juce::MemoryBlock ref;
        REQUIRE (juce::File (readDir).getChildFile (juce::String (sc.name) + ".f32").loadFileAsData (ref));
        REQUIRE (ref.getSize() == out.size() * sizeof (float));
        const auto* r = static_cast<const float*> (ref.getData());
        float worst = 0.0f;
        size_t worstAt = 0;
        for (size_t i = 0; i < out.size(); ++i)
            if (std::abs (out[i] - r[i]) > worst)
            {
                worst = std::abs (out[i] - r[i]);
                worstAt = i;
            }
        INFO ("worst difference " << worst << " at sample " << worstAt / 2);
        CHECK (worst < 1e-6f);
    }
}

TEST_CASE ("dice: rolls land on the timeline's snap grid", "[host][dice]")
{
    constexpr int T = glitch::ticksPerSixteenth;
    Harness h;

    // Every edge sits on the grid counted from its bar line, or on a bar's end.
    auto onGrid = [] (std::int32_t tick, int bar, int grid)
    {
        const int inBar = tick % bar;
        return inBar % grid == 0;
    };
    auto check = [&] (const glitch::RegionList& rs, std::int32_t from, std::int32_t to, int bar, int grid)
    {
        REQUIRE_FALSE (rs.empty());
        for (const auto& r : rs)
        {
            if (r.end() <= from || r.start >= to)
                continue;
            REQUIRE (r.start >= from);
            REQUIRE (r.end() <= to);
            REQUIRE (onGrid (r.start, bar, grid));
            REQUIRE (onGrid (r.end(), bar, grid));
        }
    };

    for (auto snap : { glitch::Snap::quarter, glitch::Snap::eighthTriplet, glitch::Snap::thirtySecond })
    {
        h.proc.setTimelineSnap (snap);
        const int grid = glitch::snapTicks (snap);
        for (int seed : { 0, 3, 11 })
        {
            h.setParam ("seq_seed", (float) seed);
            h.proc.setLoopRegions ({});
            h.proc.randomizeActivePattern (true);
            check (h.proc.getLoopRegions(), 0, 16 * T, 16 * T, grid);

            h.proc.clearSongBars (0, 8);
            h.proc.randomizeSongBars (2, 4, true);
            check (h.proc.getSongRegions(), 2 * 16 * T, 6 * 16 * T, 16 * T, grid);
        }
    }

    // A bar the grid doesn't divide (3/8 under 1/4) ends on a shorter cell;
    // every bar still restarts the grid from its line.
    h.proc.setManualMeter ({ 3, 8 });
    h.proc.setTimelineSnap (glitch::Snap::quarter);
    h.setParam ("seq_seed", 9.0f);
    h.proc.clearSongBars (0, 8);
    h.proc.randomizeSongBars (0, 8, true);
    const int bar = 6 * T;
    h.proc.clearSongBars (0, 64); // the 4/4 rolls above reach past these bars
    h.proc.randomizeSongBars (0, 8, true);
    for (const auto& r : h.proc.getSongRegions())
    {
        REQUIRE (r.end() <= 8 * bar);
        REQUIRE (onGrid (r.start, bar, 4 * T));
        REQUIRE ((r.end() % bar == 0 || onGrid (r.end(), bar, 4 * T)));
    }
    h.proc.setManualMeter ({ 4, 4 });
}
