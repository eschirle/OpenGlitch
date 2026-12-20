// Host-simulation tests: drive the full JUCE processor with a fake
// AudioPlayHead (transport, tempo, ppq) the way a DAW does. This is the layer
// pluginval and the DSP tests both miss.
#include <catch2/catch_test_macros.hpp>
#include <atomic>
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

    juce::Optional<juce::AudioPlayHead::PositionInfo> getPosition() const override
    {
        juce::AudioPlayHead::PositionInfo info;
        if (provideBpm)
            info.setBpm (bpm);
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

    void setAllSteps (float v)
    {
        for (int i = 1; i <= 16; ++i)
            setParam ("step_" + juce::String (i), v);
    }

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

    // Back to A: the step parameters must reload as the cleared grid.
    h.setParam ("pattern_select", 0.0f);
    pumpMessages();
    REQUIRE (h.proc.getActivePattern() == 0);
    for (int i = 1; i <= 16; ++i)
        REQUIRE (juce::exactlyEqual (h.proc.apvts.getRawParameterValue ("step_" + juce::String (i))->load(), 0.0f));

    h.run (0.4);
    std::vector<float> inA;
    auto outA = h.run (1.0, &inA);
    REQUIRE (maxDiff (outA, inA) < 0.2f); // A plays dry

    h.setParam ("pattern_select", 1.0f);
    pumpMessages();
    for (int i = 1; i <= 16; ++i)
        REQUIRE (juce::exactlyEqual (h.proc.apvts.getRawParameterValue ("step_" + juce::String (i))->load(), 7.0f));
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
        REQUIRE (juce::exactlyEqual (h2.proc.apvts.getRawParameterValue ("step_" + juce::String (i))->load(), 0.0f));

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
    auto runGrid = [] (std::initializer_list<std::pair<int, float>> cells)
    {
        Harness h;
        h.playhead.playing = true;
        h.setAllSteps (0.0f);
        for (const auto& [step, v] : cells)
            h.setParam ("step_" + juce::String (step), v);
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
        for (auto* id : { "fx_mod_freq", "fx_gate_rate", "fx3_pan", "fx7_post_freq" })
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
    h.setParam ("step_1", 3.0f);
    h.setParam ("seq_length", 4.0f);
    h.proc.shiftActivePattern (1);
    REQUIRE (juce::exactlyEqual (h.proc.apvts.getRawParameterValue ("step_2")->load(), 3.0f));
    h.proc.shiftActivePattern (1);
    h.proc.shiftActivePattern (1);
    h.proc.shiftActivePattern (1); // full cycle within length 4: back to the start
    REQUIRE (juce::exactlyEqual (h.proc.apvts.getRawParameterValue ("step_1")->load(), 3.0f));
    REQUIRE (juce::exactlyEqual (h.proc.apvts.getRawParameterValue ("step_2")->load(), 0.0f));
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

TEST_CASE ("timeline model: regions round-trip through cell values", "[ui][timeline]")
{
    using namespace timeline;
    const Cells cells { 3, 0, 7, 10, 10, 0, 10, 1, 0, 0, 0, 0, 5, 10, 10, 10 };
    const auto rs = regionsFrom (cells, 16);
    REQUIRE (rs.size() == 4); // the orphan Tie at step 7 continues dry: empty lane
    REQUIRE ((rs[1].start == 2 && rs[1].length == 3 && rs[1].effect == 7));
    REQUIRE ((rs[3].start == 12 && rs[3].length == 4 && rs[3].effect == 5));
    REQUIRE (regionAt (rs, 4) == 1);
    REQUIRE (regionAt (rs, 6) == -1);
    REQUIRE (regionAt (rs, 15) == 3);

    auto expected = cells;
    expected[6] = 0;
    REQUIRE (cellsFrom (rs, cells.size()) == expected);
}

TEST_CASE ("timeline model: leading Ties continue the region wrapping from the loop end", "[ui][timeline]")
{
    using namespace timeline;
    // A span rotated across the loop boundary: steps 15-16 + 1-2 are one tape stop.
    const Cells cells { 10, 10, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 10 };
    auto rs = regionsFrom (cells, 16);
    REQUIRE (rs.front().continuation);
    REQUIRE (rs.front().effect == 1);
    REQUIRE (rs.front().length == 2);
    REQUIRE (cellsFrom (rs, cells.size()) == cells); // written back as Ties, not a retrigger

    // Untouched by edits elsewhere...
    REQUIRE (moved (cells, 16, 4, 6)[0] == tie);
    // ...but once the wrapping region changes it stands on its own.
    const auto recol = recoloured (cells, 16, 14, 6);
    REQUIRE (recol[0] == 1);
    REQUIRE (recol[1] == tie);

    // The song grid doesn't wrap: leading Ties there are just empty.
    REQUIRE (regionsFrom (cells, 0).front().start == 4);
}

TEST_CASE ("timeline model: inserting overwrites, trims and keeps the tail", "[ui][timeline]")
{
    using namespace timeline;
    Cells cells (16, 0);
    cells = drawn (cells, 16, 7, 0, 7);  // gater over the first half bar
    REQUIRE (cells[0] == 7);
    for (int i = 1; i < 8; ++i)
        REQUIRE (cells[(size_t) i] == tie);

    cells = drawn (cells, 16, 3, 5, 2);  // drawn right-to-left inside it
    REQUIRE (cells[0] == 7);
    REQUIRE (cells[1] == tie);
    REQUIRE (cells[2] == 3);
    REQUIRE (cells[5] == tie);
    REQUIRE (cells[6] == 7);              // the gater's tail retriggers after
    REQUIRE (cells[7] == tie);
    REQUIRE (cells[8] == 0);
}

TEST_CASE ("timeline model: song regions cross bar lines", "[ui][timeline]")
{
    using namespace timeline;
    Cells song (64, 0);
    song = drawn (song, 0, 5, 14, 17); // reverser from bar 1 beat 4.3 into bar 2
    const auto rs = regionsFrom (song, 0);
    REQUIRE (rs.size() == 1);
    REQUIRE ((rs[0].start == 14 && rs[0].length == 4));
    song = moved (song, 0, 15, 40);    // grab it anywhere, drop it in bar 3
    REQUIRE (song[14] == 0);
    REQUIRE (song[40] == 5);
    REQUIRE (song[43] == tie);
}

TEST_CASE ("timeline gestures drive the step parameters", "[host][ui][timeline]")
{
    Harness h;
    GlitchTimeline view (h.proc);
    auto step = [&] (int i)
    {
        return (int) std::lround (h.proc.apvts.getRawParameterValue ("step_" + juce::String (i))->load());
    };
    for (int i = 1; i <= 16; ++i)
        h.setParam ("step_" + juce::String (i), 0.0f);

    // Drop a chip on an empty 16th: a one-step region.
    view.dropEffect (3, 4);
    REQUIRE (step (5) == 3);
    REQUIRE (step (6) == 0);

    // Stretch it to a beat from its right edge.
    view.resizeRegion (4, 4, 8);
    REQUIRE (step (5) == 3);
    for (int i = 6; i <= 8; ++i)
        REQUIRE (step (i) == 10);
    REQUIRE (step (9) == 0);

    // Dropping onto an existing region recolours it, keeping its span.
    view.dropEffect (6, 6);
    REQUIRE (step (5) == 6);
    REQUIRE (step (8) == 10);

    // Move it to the downbeat: the old spot is cleared.
    view.moveRegion (4, 0);
    REQUIRE (step (1) == 6);
    REQUIRE (step (4) == 10);
    REQUIRE (step (5) == 0);

    // Moves clamp at the end of the bar.
    view.moveRegion (0, 15);
    REQUIRE (step (13) == 6);
    REQUIRE (step (16) == 10);

    // Pull the left edge in.
    view.resizeRegion (12, 14, 16);
    REQUIRE (step (13) == 0);
    REQUIRE (step (15) == 6);
    REQUIRE (step (16) == 10);

    // Draw across a region: it is overwritten.
    view.drawRegion (2, 13, 15);
    REQUIRE (step (14) == 2);
    REQUIRE (step (16) == 10);

    view.removeRegion (15);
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
    view.dropEffect (6, 16 + 8);
    view.resizeRegion (24, 24, 36);
    REQUIRE (h.proc.getSongCell (24) == 6);
    for (int c = 25; c < 36; ++c)
        REQUIRE (h.proc.getSongCell (c) == 10);
    REQUIRE (h.proc.getSongCell (36) == 0);
    REQUIRE (h.proc.getSongCell (8) == 0); // bar 1 untouched: nothing repeats

    // The loop pattern is a separate thing and stays as it was.
    REQUIRE (juce::exactlyEqual (h.proc.apvts.getRawParameterValue ("step_10")->load(), 6.0f)); // demo pattern

    view.removeRegion (30);
    for (int c = 0; c < 64; ++c)
        REQUIRE (h.proc.getSongCell (c) == 0);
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
    const int lastBar = OpenGlitchAudioProcessor::maxSongBars - 1;
    std::vector<int> bar (16, 10);
    bar[0] = 7; // gater across the very last bar Song mode can hold
    h.proc.writeSongCells (lastBar * 16, bar);
    h.playhead.playing = true;
    h.playhead.ppq = (double) OpenGlitchAudioProcessor::maxSongBars * 4.0 - 1.0; // its last beat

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
    REQUIRE (h2.proc.getSongCell (63 * 16) == 499 % 10);
}

TEST_CASE ("loop mode: a two-bar pattern plays its second bar", "[host][pattern]")
{
    Harness h;
    for (int i = 1; i <= 32; ++i)
        h.setParam ("step_" + juce::String (i), i == 17 ? 7.0f : (i > 17 ? 10.0f : 0.0f));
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
    auto step = [&] (int i)
    {
        return (int) std::lround (h.proc.apvts.getRawParameterValue ("step_" + juce::String (i))->load());
    };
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
        h.setParam ("lfo1_target", (float) lfo::crushRate);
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

TEST_CASE ("host: filter sweeps and master volume are audible", "[host][sweep]")
{
    auto runWith = [] (std::initializer_list<std::pair<const char*, float>> params)
    {
        Harness h;
        h.playhead.playing = true;
        h.setAllSteps (0.0f);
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
    auto crusherStill = runWith ({ { "step_1", 6.0f }, { "step_2", 10.0f }, { "step_3", 10.0f },
                                   { "step_4", 10.0f }, { "fx6_post_mode", 1.0f },
                                   { "fx6_post_freq", 8000.0f } });
    auto crusherSwept = runWith ({ { "step_1", 6.0f }, { "step_2", 10.0f }, { "step_3", 10.0f },
                                   { "step_4", 10.0f }, { "fx6_post_mode", 1.0f },
                                   { "fx6_post_freq", 8000.0f }, { "fx6_sweep_shape", 1.0f },
                                   { "fx6_sweep_amt", -3.0f } });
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
