// Renders short demo WAVs of the engine — the whole demo pattern plus each
// effect soloed — for A/B listening against the original dBlue Glitch 1.3 in
// a DAW. Runs the whole plugin at its default settings, feeding a
// deterministic drum loop (kick / snare / hats on a 16th grid) so the
// glitching has transients to chew on instead of a bare sine.
//
//   OpenGlitchRender [output-dir]     (default: renders/ under the cwd)
#include <functional>

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include "PluginProcessor.h"

namespace
{
constexpr int SR = 48000;
constexpr int stepSamples = 6000; // one 16th at 120bpm, and a multiple of 8
constexpr double twoPi = 6.283185307179586;

struct Rng // xorshift: deterministic noise, same WAV every run
{
    uint32_t s = 0x9e3779b9u;
    float next()
    {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return (float) (int32_t) s / 2147483648.0f;
    }
};

// 2-bar loop: kick on 1 and 3, snare on 2 and 4, hats on the off-8ths.
std::vector<float> makeDrumLoop (int totalSamples)
{
    std::vector<float> mono ((size_t) totalSamples, 0.0f);
    Rng rng;

    auto addHit = [&] (int at, const std::function<float (double, Rng&)>& voice, double lengthSec)
    {
        const int n = (int) (lengthSec * SR);
        for (int i = 0; i < n && at + i < totalSamples; ++i)
            mono[(size_t) (at + i)] += voice ((double) i / SR, rng);
    };

    auto kick = [] (double t, Rng&)
    {
        const double ph = twoPi * (50.0 * t + 70.0 * 0.02 * (1.0 - std::exp (-t / 0.02)));
        return 0.85f * (float) (std::sin (ph) * std::exp (-t / 0.09));
    };
    auto snare = [] (double t, Rng& r)
    {
        return (float) (0.4 * r.next() * std::exp (-t / 0.045)
                        + 0.3 * std::sin (twoPi * 185.0 * t) * std::exp (-t / 0.03));
    };
    auto hat = [] (double t, Rng& r)
    {
        return 0.3f * r.next() * (float) std::exp (-t / 0.015);
    };

    for (int at = 0; at < totalSamples; at += stepSamples)
    {
        const int p = (at / stepSamples) % 16;
        if (p % 8 == 0)
            addHit (at, kick, 0.15);
        if (p % 8 == 4)
            addHit (at, snare, 0.12);
        if (p % 2 == 1)
            addHit (at, hat, 0.05);
    }

    std::vector<float> interleaved ((size_t) totalSamples * 2);
    for (int i = 0; i < totalSamples; ++i)
    {
        const float v = std::clamp (mono[(size_t) i], -0.95f, 0.95f);
        interleaved[(size_t) i * 2] = v;
        interleaved[(size_t) i * 2 + 1] = v;
    }
    return interleaved;
}

struct PlayHead : juce::AudioPlayHead
{
    double ppq = 0.0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setBpm (120.0);
        info.setIsPlaying (true);
        info.setPpqPosition (ppq);
        return info;
    }
};

// Plays the demo pattern (no cells) or a pattern of 16th cells.
std::vector<float> render (const std::vector<int>& cells, double seconds)
{
    constexpr int block = 512;
    OpenGlitchAudioProcessor processor;
    PlayHead playHead;
    processor.setPlayHead (&playHead);
    processor.setPlayConfigDetails (2, 2, (double) SR, block);
    if (! cells.empty())
        processor.setLoopCells (cells);
    processor.prepareToPlay ((double) SR, block);

    const int total = ((int) (seconds * SR) / block) * block;
    const auto input = makeDrumLoop (total);
    std::vector<float> out;
    out.reserve ((size_t) total * 2);
    juce::AudioBuffer<float> audio (2, block);
    juce::MidiBuffer midi;
    for (int start = 0; start < total; start += block)
    {
        for (int i = 0; i < block * 2; ++i)
            audio.setSample (i % 2, i / 2, input[(size_t) (start * 2 + i)]);
        playHead.ppq = (double) start / SR * 2.0;
        processor.processBlock (audio, midi);
        for (int i = 0; i < block * 2; ++i)
            out.push_back (audio.getSample (i % 2, i / 2));
    }
    return out;
}

bool writeWav (const juce::File& file, const std::vector<float>& interleaved)
{
    file.deleteFile();
    juce::WavAudioFormat format;
    auto stream = file.createOutputStream();
    if (stream == nullptr)
        return false;
    std::unique_ptr<juce::AudioFormatWriter> writer (
        format.createWriterFor (stream.get(), (double) SR, 2, 24, {}, 0));
    if (writer == nullptr)
        return false;
    stream.release(); // the writer owns it now

    const int numSamples = (int) (interleaved.size() / 2);
    juce::AudioBuffer<float> buffer (2, numSamples);
    for (int i = 0; i < numSamples; ++i)
    {
        buffer.setSample (0, i, interleaved[(size_t) i * 2]);
        buffer.setSample (1, i, interleaved[(size_t) i * 2 + 1]);
    }
    return writer->writeFromAudioSampleBuffer (buffer, 0, numSamples);
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    const auto outDir = juce::File::getCurrentWorkingDirectory()
                            .getChildFile (argc > 1 ? argv[1] : "renders");
    outDir.createDirectory();

    struct Scene
    {
        juce::String name;
        std::vector<int> cells;
    };
    std::vector<Scene> scenes { { "demo", {} } };
    // Each effect across beats 1 and 3, with a dry beat after each.
    static const char* const names[] = { "tapestop", "modulator", "retrigger", "shuffler", "reverser",
                                         "crusher", "gater", "delay", "stretcher" };
    for (int effect = 1; effect <= 9; ++effect)
    {
        std::vector<int> cells (16, 0);
        for (int start : { 0, 8 })
            for (int k = 0; k < 4; ++k)
                cells[(size_t) (start + k)] = k == 0 ? effect : OpenGlitchAudioProcessor::tieValue;
        scenes.push_back ({ "fx" + juce::String (effect) + "_" + names[effect - 1], cells });
    }

    int failures = 0;
    for (const auto& scene : scenes)
    {
        const auto file = outDir.getChildFile (scene.name + ".wav");
        const bool ok = writeWav (file, render (scene.cells, 4.0));
        std::printf ("%-22s %s\n", scene.name.toRawUTF8(), ok ? file.getFullPathName().toRawUTF8() : "FAILED");
        failures += ok ? 0 : 1;
    }
    return failures == 0 ? 0 : 1;
}
