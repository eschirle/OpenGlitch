#include "PluginProcessor.h"

#include <cmath>
#include <cstdint>
#include <limits>

#include <juce_audio_formats/juce_audio_formats.h>

#include "PluginEditor.h"

namespace
{
juce::AudioParameterFloatAttributes percentAttributes()
{
    return juce::AudioParameterFloatAttributes().withStringFromValueFunction (
        [] (float v, int) { return juce::String ((int) std::round (v * 100.0f)) + " %"; });
}

std::unique_ptr<juce::AudioParameterFloat> makeFloat (const char* id, const char* name,
                                                      float min, float max, float def,
                                                      float skewCentre, const char* label)
{
    juce::NormalisableRange<float> range (min, max);
    if (skewCentre > 0.0f)
        range.setSkewForCentre (skewCentre);
    return std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID (id, 1), name, range, def,
        juce::AudioParameterFloatAttributes().withLabel (label).withStringFromValueFunction (
            [] (float v, int) { return juce::String (v, 2); }));
}

std::unique_ptr<juce::AudioParameterFloat> makeHz (const char* id, const char* name,
                                                   float min, float max, float def, float skewCentre)
{
    juce::NormalisableRange<float> range (min, max);
    range.setSkewForCentre (skewCentre);
    return std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID (id, 1), name, range, def,
        juce::AudioParameterFloatAttributes().withLabel ("Hz").withStringFromValueFunction (
            [] (float v, int)
            {
                return v >= 1000.0f ? juce::String (v / 1000.0f, 1) + "k"
                                    : juce::String (v, 0);
            }));
}

std::unique_ptr<juce::AudioParameterInt> makeInt (const char* id, const char* name,
                                                  int min, int max, int def, const char* label)
{
    return std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID (id, 1), name, min, max, def,
        juce::AudioParameterIntAttributes().withLabel (label));
}
} // namespace

// The Glitch 2 versions' own parameters, at Glitch 2's defaults, and the
// switch between the two versions of each effect that has two.
static std::unique_ptr<juce::AudioProcessorParameterGroup> createGlitch2Group (const juce::StringArray& effectNames)
{
    auto group = std::make_unique<juce::AudioProcessorParameterGroup> ("glitch2", "Glitch 2", "|");
    for (int n = OpenGlitchAudioProcessor::firstWithTwoVersions; n <= 9; ++n)
        group->addChild (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID ("fx" + juce::String (n) + "_engine", 1), effectNames[n] + " Version",
            juce::StringArray { "Glitch 2", "OpenGlitch" }, 0));

    auto percent = [&] (const char* id, const char* name, float initial, float min = 0.0f, float max = 1.0f)
    {
        group->addChild (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID (id, 1), juce::String ("G2 ") + name,
            juce::NormalisableRange<float> (min, max), initial, percentAttributes()));
    };
    auto choice = [&] (const char* id, const char* name, const juce::StringArray& items, int initial)
    {
        group->addChild (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID (id, 1), juce::String ("G2 ") + name, items, initial));
    };
    auto note = [&] (const char* id, const char* name, const glitch2::NoteList& notes, const char* initial)
    {
        juce::StringArray items;
        for (const auto& n : notes)
            items.add (n.name);
        choice (id, name, items, glitch2::indexOf (notes, initial));
    };
    auto number = [&] (const char* id, const char* name, float min, float max, float initial, float centre, const char* label, int decimals)
    {
        juce::NormalisableRange<float> range (min, max);
        if (centre > min)
            range.setSkewForCentre (centre);
        group->addChild (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID (id, 1), juce::String ("G2 ") + name, range, initial,
            juce::AudioParameterFloatAttributes().withLabel (label).withStringFromValueFunction (
                [decimals] (float v, int) { return juce::String (v, decimals); })));
    };
    auto followerTimes = [&] (const char* attackId, const char* releaseId, const juce::String& name)
    {
        number (attackId, (name + " Env Attack").toRawUTF8(), 0.5f, 250.0f, 2.5f, 20.0f, "ms", 1);
        number (releaseId, (name + " Env Release").toRawUTF8(), 0.5f, 250.0f, 25.0f, 20.0f, "ms", 1);
    };

    note ("g2_tape_down", "Tape Slow Down", glitch2::tapeNotes(), "Region"); // Glitch 2 itself: 1/4
    note ("g2_tape_up", "Tape Speed Up", glitch2::tapeNotes(), "1/1");
    choice ("g2_tape_mode", "Tape Play Mode", { "Stop/Start", "Stop", "Start/Stop", "Start" }, 1);

    number ("g2_mod_freq", "Mod Frequency", 1.0f, 5000.0f, 440.0f, 200.0f, "Hz", 0);
    percent ("g2_mod_depth", "Mod Depth", 1.0f);
    percent ("g2_mod_osc", "Mod Osc Volume", 0.0f);
    number ("g2_mod_fm", "Mod FM Depth", -5000.0f, 5000.0f, 0.0f, -5000.0f, "Hz", 0);
    followerTimes ("g2_mod_attack", "g2_mod_release", "Mod");
    percent ("g2_mod_spread", "Mod Spread", 0.0f, -1.0f);

    note ("g2_retrig_start", "Retrig Initial", glitch2::retrigNotes(), "1/64");
    note ("g2_retrig_end", "Retrig Final", glitch2::retrigNotes(), "1/64"); // same as Initial: they start linked
    percent ("g2_retrig_glide", "Retrig Glide", 1.0f, 0.0f, 2.0f); // of the region; past 100% it stops short of the final length
    percent ("g2_retrig_decay", "Retrig Decay", 0.0f, 0.0f, 2.0f); // 100%: silent as the region ends
    group->addChild (std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID ("g2_retrig_pitch", 1), "G2 Retrig Pitch", -24, 12, 0,
        juce::AudioParameterIntAttributes().withLabel ("st").withStringFromValueFunction (
            [] (int v, int) { return (v > 0 ? "+" : "") + juce::String (v); })));
    // Linked, the final length is the initial one, so every repeat is alike.
    group->addChild (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID ("g2_retrig_link", 1), "G2 Retrig Link", true));

    note ("g2_shuf_size", "Shuffle Size", glitch2::stepNotes(), "1/16");
    group->addChild (makeInt ("g2_shuf_range", "G2 Shuffle Range", 1, 8, 2, "beats"));
    percent ("g2_shuf_reverse", "Shuffle Reverse", 0.0f);

    note ("g2_rev_length", "Reverse Length", glitch2::reverseNotes(), "Region");
    group->addChild (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID ("g2_rev_bounce", 1), "G2 Reverse Bounce", false));

    number ("g2_lofi_freq", "Crush Frequency", 1.0f, 22050.0f, 4000.0f, 2500.0f, "Hz", 0); // Glitch 2 itself: 11025
    group->addChild (makeInt ("g2_lofi_bits", "G2 Crush Bits", 1, 16, 8, "bits")); // Glitch 2 itself: 1 to 13
    choice ("g2_lofi_type", "Crush Type", { "Signed", "Unsigned" }, 0);
    number ("g2_lofi_fm", "Crush FM Depth", -10000.0f, 10000.0f, 0.0f, -10000.0f, "Hz", 0);
    followerTimes ("g2_lofi_attack", "g2_lofi_release", "Crush");

    note ("g2_gate_step", "Gate Step", glitch2::gateNotes(), "1/16");
    percent ("g2_gate_smooth", "Gate Smoothing", 0.05f);
    percent ("g2_gate_duty", "Gate Duty", 0.5f, 0.05f, 0.95f); // the open share of a step

    note ("g2_delay_time", "Delay Time", glitch2::stepNotes(), "1/16");
    percent ("g2_delay_feedback", "Delay Feedback", 0.5f, 0.0f, 0.95f);

    percent ("g2_str_speed", "Stretch Speed", 0.25f);
    number ("g2_str_grain", "Stretch Grain", 1.0f, 100.0f, 25.0f, 0.0f, "ms", 1);
    percent ("g2_str_smooth", "Stretch Smoothing", 0.5f);
    percent ("g2_str_jitter", "Stretch Jitter", 0.0f);
    number ("g2_str_gm", "Stretch GM Depth", -50.0f, 50.0f, 0.0f, -50.0f, "ms", 1);
    followerTimes ("g2_str_attack", "g2_str_release", "Stretch");
    return group;
}

const char* const OpenGlitchAudioProcessor::g2Ids[numG2Params] = {
    "g2_tape_down", "g2_tape_up", "g2_tape_mode", "g2_mod_freq", "g2_mod_depth", "g2_mod_osc", "g2_mod_fm",
    "g2_mod_attack", "g2_mod_release", "g2_mod_spread",
    "g2_retrig_start", "g2_retrig_end", "g2_retrig_glide", "g2_retrig_decay", "g2_retrig_pitch", "g2_retrig_link",
    "g2_shuf_size", "g2_shuf_range", "g2_shuf_reverse",
    "g2_rev_length", "g2_rev_bounce",
    "g2_lofi_freq", "g2_lofi_bits", "g2_lofi_type", "g2_lofi_fm", "g2_lofi_attack", "g2_lofi_release",
    "g2_gate_step", "g2_gate_smooth", "g2_gate_duty",
    "g2_delay_time", "g2_delay_feedback",
    "g2_str_speed", "g2_str_grain", "g2_str_smooth", "g2_str_jitter", "g2_str_gm", "g2_str_attack", "g2_str_release"
};

const std::vector<OpenGlitchAudioProcessor::LfoTarget>& OpenGlitchAudioProcessor::lfoTargets()
{
    static const auto all = []
    {
        // In the order of lfo::Target.
        std::vector<LfoTarget> t { { "", "Off", "" } };
        auto add = [&t] (const char* menu, std::initializer_list<std::pair<const char*, const char*>> knobs)
        {
            for (const auto& [name, param] : knobs)
                t.push_back ({ menu, name, param });
        };
        auto addOutputs = [&t, effect = 0] (const char* menu, const juce::String& name) mutable
        {
            const auto id = "fx" + juce::String (++effect) + "_";
            for (const auto& [knob, param] : std::initializer_list<std::pair<const char*, const char*>> {
                     { " Filter", "post_freq" }, { " Pan", "pan" }, { " Mix", "mix" }, { " Gain", "gain" }, { " Sweep", "sweep_amt" } })
                t.push_back ({ menu, name + knob, id + param });
        };
        add ("Master", { { "Chaos", "seq_chaos" }, { "Drive", "master_drive" }, { "Drive Mix", "master_drive_mix" },
                         { "Resonance", "master_reso" }, { "Filter Freq", "master_lowpass" }, { "Filter Mix", "master_filter_mix" },
                         { "Filter Sweep", "master_sweep_amt" }, { "Step Envelope", "seq_stepenv" },
                         { "Master Mix", "master_mix" }, { "Volume", "master_volume" } });
        add ("TapeStop", { { "Tape Slow Down", "g2_tape_down" }, { "Tape Speed Up", "g2_tape_up" } });
        addOutputs ("TapeStop", "Tape");
        add ("Modulator", { { "Mod Freq", "g2_mod_freq" }, { "Mod Depth", "g2_mod_depth" }, { "Mod Freq Mod", "g2_mod_fm" },
                            { "Mod Osc Vol", "g2_mod_osc" }, { "Mod Spread", "g2_mod_spread" },
                            { "Mod Attack", "g2_mod_attack" }, { "Mod Release", "g2_mod_release" } });
        addOutputs ("Modulator", "Mod");
        add ("Retrigger", { { "Retrig Initial", "g2_retrig_start" }, { "Retrig Final", "g2_retrig_end" },
                            { "Retrig Glide", "g2_retrig_glide" }, { "Retrig Decay", "g2_retrig_decay" },
                            { "Retrig Pitch", "g2_retrig_pitch" } });
        addOutputs ("Retrigger", "Retrig");
        add ("Shuffler", { { "Shuffle Size", "g2_shuf_size" }, { "Shuffle Range", "g2_shuf_range" },
                           { "Shuffle Reverse", "g2_shuf_reverse" } });
        addOutputs ("Shuffler", "Shuffle");
        add ("Reverser", { { "Reverse Length", "g2_rev_length" } });
        addOutputs ("Reverser", "Reverse");
        add ("Crusher", { { "Crush Freq", "g2_lofi_freq" }, { "Crush Bits", "g2_lofi_bits" }, { "Crush Freq Mod", "g2_lofi_fm" },
                          { "Crush Attack", "g2_lofi_attack" }, { "Crush Release", "g2_lofi_release" } });
        addOutputs ("Crusher", "Crush");
        add ("Gater", { { "Gate Step", "g2_gate_step" }, { "Gate Smooth", "g2_gate_smooth" }, { "Gate Duty", "g2_gate_duty" } });
        addOutputs ("Gater", "Gate");
        add ("Delay", { { "Delay Time", "g2_delay_time" }, { "Delay Feedback", "g2_delay_feedback" } });
        addOutputs ("Delay", "Delay");
        add ("Stretcher", { { "Stretch Speed", "g2_str_speed" } });
        addOutputs ("Stretcher", "Stretch");
        t.push_back ({ "", "LFO1 Rate", "" });
        t.push_back ({ "", "LFO1 Depth", "" });
        jassert ((int) t.size() == lfo::numTargets);
        return t;
    }();
    return all;
}

float OpenGlitchAudioProcessor::modulate (int target, float value) const noexcept
{
    const float c = modContrib[target];
    if (juce::exactlyEqual (c, 0.0f))
        return value;
    if (lfo::hasOwnRange (target))
        return lfo::applyMod (target, value, (double) c);
    const auto& range = modRange[target];
    return range.convertFrom0to1 (juce::jlimit (0.0f, 1.0f, range.convertTo0to1 (value) + 0.5f * c));
}

float OpenGlitchAudioProcessor::outputKnob (int effect, lfo::Output knob) const noexcept
{
    const auto* raw = knob == lfo::outSweep ? sweepRaw[effect - 1][1] : postRaw[effect - 1][1 + knob];
    return modulate (lfo::outputsOf[effect - 1] + knob, raw->load (std::memory_order_relaxed));
}

juce::AudioProcessorValueTreeState::ParameterLayout OpenGlitchAudioProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    const juce::StringArray effectNames { "Dry", "Tape Stop", "Modulator", "Retrigger", "Shuffler",
                                          "Reverser", "Crusher", "Gater", "Delay", "Stretcher" };

    // The arrangement itself (regions) is plugin state, not parameters: an
    // event list can't be a fixed set of automatable values.
    auto sequencer = std::make_unique<juce::AudioProcessorParameterGroup> ("sequencer", "Sequencer", "|");
    sequencer->addChild (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("seq_mode", 2), "Sequencer Mode", juce::StringArray { "Loop", "Song" }, 0));
    sequencer->addChild (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("seq_chaos", 1), "Chaos",
        juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, percentAttributes()));
    juce::StringArray patternNames;
    for (int i = 1; i <= 16; ++i)
        patternNames.add (juce::String (i));
    sequencer->addChild (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("pattern_select", 1), "Pattern", patternNames, 0));
    sequencer->addChild (makeInt ("seq_length", "Pattern Length", 1, maxLoopSteps, 16, "steps"));
    sequencer->addChild (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("seq_swing", 1), "Swing",
        juce::NormalisableRange<float> (0.0f, 0.5f), 0.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction (
            [] (float v, int) { return juce::String ((int) std::round (v * 200.0f)) + " %"; })));
    sequencer->addChild (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("seq_declick", 1), "De-Click",
        juce::NormalisableRange<float> (1.0f, 30.0f), 5.0f,
        juce::AudioParameterFloatAttributes().withLabel ("ms").withStringFromValueFunction (
            [] (float v, int) { return juce::String (v, 1); })));
    sequencer->addChild (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("seq_stepenv", 1), "Step Envelope",
        juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, percentAttributes()));
    sequencer->addChild (makeInt ("seq_seed", "Seed", 0, 999, 0, ""));
    layout.add (std::move (sequencer));

    // Per-effect output strips: filter/pan/mix/gain per effect, applied by a
    // shared post stage snapped to whichever effect fires.
    auto post = std::make_unique<juce::AudioProcessorParameterGroup> ("fx_post", "Effect Output", "|");
    for (int n = 1; n <= 9; ++n)
    {
        const auto pid = [n] (const char* s) { return "fx" + juce::String (n) + "_" + s; };
        const auto pname = [&] (const char* s) { return effectNames[n] + " " + s; };
        post->addChild (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID (pid ("post_mode"), 1), pname ("Filter"),
            juce::StringArray { "Off", "Lowpass", "Highpass", "Bandpass", "Bandstop" }, 0)); // bandstop: Glitch 2 only
        post->addChild (makeHz (pid ("post_freq").toRawUTF8(), pname ("Filter Freq").toRawUTF8(),
                                100.0f, 20000.0f, 1840.0f, 2000.0f));
        post->addChild (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID (pid ("pan"), 1), pname ("Pan"),
            juce::NormalisableRange<float> (-1.0f, 1.0f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (
                [] (float v, int)
                {
                    if (std::abs (v) < 0.01f) return juce::String ("C");
                    return (v < 0 ? "L" : "R") + juce::String ((int) std::round (std::abs (v) * 100.0f));
                })));
        post->addChild (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID (pid ("mix"), 1), pname ("Mix"),
            juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f, percentAttributes()));
        post->addChild (makeFloat (pid ("gain").toRawUTF8(), pname ("Gain").toRawUTF8(),
                                   0.0f, 2.0f, 1.0f, 0.0f, "x"));
        post->addChild (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID (pid ("sweep_shape"), 1), pname ("Sweep"),
            juce::StringArray { "Off", "Down", "Up", "Tri", "Sine", "Square" }, 0));
        post->addChild (makeFloat (pid ("sweep_amt").toRawUTF8(), pname ("Sweep Amount").toRawUTF8(),
                                   -3.0f, 3.0f, 2.0f, 0.0f, "oct"));
    }
    layout.add (std::move (post));

    // Defaults match the Glitch 2 versions where the controls allow, so
    // switching between the two starts from a similar sound.
    auto effects = std::make_unique<juce::AudioProcessorParameterGroup> ("effects", "Effects", "|");
    effects->addChild (makeFloat ("fx_stretch_speed", "Stretch Speed", 0.1f, 1.0f, 0.25f, 0.0f, "x"));
    layout.add (std::move (effects));
    layout.add (createGlitch2Group (effectNames));

    auto master = std::make_unique<juce::AudioProcessorParameterGroup> ("master", "Master", "|");
    master->addChild (makeFloat ("master_drive", "Drive", 1.0f, 10.0f, 1.0f, 0.0f, "x"));
    master->addChild (makeHz ("master_lowpass", "Filter Freq", 100.0f, 20000.0f, 20000.0f, 2000.0f));
    master->addChild (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("master_filter_type", 1), "Filter Type",
        juce::StringArray { "Lowpass", "Highpass", "Bandpass" }, 0));
    master->addChild (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("master_drive_mix", 1), "Drive Mix",
        juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f, percentAttributes()));
    master->addChild (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("master_reso", 1), "Resonance",
        juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, percentAttributes()));
    master->addChild (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("master_filter_mix", 1), "Filter Mix",
        juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f, percentAttributes()));
    master->addChild (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("master_mix", 1), "Mix",
        juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f, percentAttributes()));
    master->addChild (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("master_sweep_shape", 1), "Master Sweep",
        juce::StringArray { "Off", "Down", "Up", "Tri", "Sine", "Square" }, 0));
    master->addChild (makeFloat ("master_sweep_amt", "Master Sweep Amount", -3.0f, 3.0f, 2.0f, 0.0f, "oct"));
    master->addChild (makeFloat ("master_volume", "Volume", 0.0f, 2.0f, 1.0f, 1.0f, "x"));
    master->addChild (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID ("bypass", 1), "Bypass", false));
    layout.add (std::move (master));

    // Modulation: tempo-sync for the ring modulator, and two LFOs. LFO 2 can
    // target LFO 1's rate or depth for derivative, LFO-into-LFO motion.
    auto modulation = std::make_unique<juce::AudioProcessorParameterGroup> ("modulation", "Modulation", "|");
    modulation->addChild (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("fx_mod_sync", 1), "Mod Sync",
        juce::StringArray { "Free", "1/16", "1/8", "1/4", "1/2", "1 bar" }, 0));

    const juce::StringArray shapes { "Sine", "Triangle", "Saw", "Square", "Random" };
    const juce::StringArray rates { "1/16", "1/8", "1/4", "1/2", "1 bar", "2 bars", "4 bars" };
    juce::StringArray targets1, targets2;
    for (int i = 0; i < lfo::numTargets; ++i)
    {
        if (i < lfo::lfo1Rate)
            targets1.add (OpenGlitchAudioProcessor::lfoTargets()[(size_t) i].name);
        targets2.add (OpenGlitchAudioProcessor::lfoTargets()[(size_t) i].name);
    }

    for (int n = 1; n <= 2; ++n)
    {
        const auto id = [n] (const char* s) { return "lfo" + juce::String (n) + "_" + s; };
        const auto nm = [n] (const char* s) { return "LFO " + juce::String (n) + " " + s; };
        modulation->addChild (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID (id ("shape"), 1), nm ("Shape"), shapes, 0));
        modulation->addChild (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID (id ("rate"), 1), nm ("Rate"), rates, 4));
        modulation->addChild (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID (id ("depth"), 1), nm ("Depth"),
            juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f, percentAttributes()));
        modulation->addChild (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID (id ("target"), 1), nm ("Target"),
            n == 1 ? targets1 : targets2, 0));
    }
    layout.add (std::move (modulation));

    return layout;
}

OpenGlitchAudioProcessor::OpenGlitchAudioProcessor()
    : juce::AudioProcessor (BusesProperties()
                                .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "OpenGlitch", createParameterLayout())
{
    // std::atomic isn't zeroed by default before C++20.
    for (int b = 0; b < loopScopeBins; ++b)
    {
        scopeIn[(size_t) b].store (0.0f, std::memory_order_relaxed);
        scopeOut[(size_t) b].store (0.0f, std::memory_order_relaxed);
    }
    songScopeIn.reset (new std::atomic<std::uint8_t>[(size_t) songScopeBins]);
    songScopeOut.reset (new std::atomic<std::uint8_t>[(size_t) songScopeBins]);
    for (int b = 0; b < songScopeBins; ++b)
    {
        songScopeIn[(size_t) b].store (0, std::memory_order_relaxed);
        songScopeOut[(size_t) b].store (0, std::memory_order_relaxed);
    }

    bypassParam = dynamic_cast<juce::AudioParameterBool*> (apvts.getParameter ("bypass"));
    jassert (bypassParam != nullptr);

    static const char* const linkedIds[] = {
        "seq_chaos", "seq_length", "seq_swing", "seq_declick", "seq_stepenv", "seq_seed",
        "fx_stretch_speed",
        "master_drive", "master_drive_mix", "master_lowpass", "master_filter_type",
        "master_reso", "master_filter_mix", "master_mix", "bypass"
    };

    for (auto* id : linkedIds)
    {
        auto* raw = apvts.getRawParameterValue (id);
        jassert (raw != nullptr); // parameter ID must match the Pd receiver name
        paramLinks.push_back ({ hv_stringToHash (id), raw, std::numeric_limits<float>::quiet_NaN() });
    }

    // LFO wiring: which pushed receivers can be modulated, and the LFO params.
    static const std::pair<const char*, int> modTargets[] = {
        { "master_lowpass", lfo::filterFreq }, { "master_drive", lfo::drive },
        { "seq_chaos", lfo::chaos }, { "seq_stepenv", lfo::stepEnv }, { "master_drive_mix", lfo::driveMix },
        { "master_reso", lfo::resonance }, { "master_filter_mix", lfo::filterMix }, { "master_mix", lfo::masterMix },
        { "fx_stretch_speed", lfo::stretchSpeed },
    };
    for (auto& link : paramLinks)
        for (const auto& [id, target] : modTargets)
            if (link.hash == hv_stringToHash (id))
                link.modTarget = target;

    static const char* const lfoIds[] = { "shape", "rate", "depth", "target" };
    for (int n = 0; n < 2; ++n)
        for (int i = 0; i < 4; ++i)
            lfoRaw[n][i] = apvts.getRawParameterValue ("lfo" + juce::String (n + 1) + "_" + lfoIds[i]);
    modSyncRaw = apvts.getRawParameterValue ("fx_mod_sync");
    for (int i = 0; i < lfo::numTargets; ++i)
        if (const auto& id = lfoTargets()[(size_t) i].param; id.isNotEmpty())
        {
            jassert (apvts.getParameter (id) != nullptr);
            modRange[i] = apvts.getParameterRange (id);
        }

    static const char* const postIds[] = { "post_mode", "post_freq", "pan", "mix", "gain" };
    static const char* const postReceivers[] = { "glitch_post_mode", "glitch_post_freq",
                                                 "glitch_post_pan", "glitch_post_mix",
                                                 "glitch_post_gain" };
    for (int n = 0; n < 9; ++n)
        for (int k = 0; k < 5; ++k)
            postRaw[n][k] = apvts.getRawParameterValue ("fx" + juce::String (n + 1) + "_" + postIds[k]);
    for (int k = 0; k < 5; ++k)
        postHash[k] = hv_stringToHash (postReceivers[k]);
    seedRaw = apvts.getRawParameterValue ("seq_seed");
    for (int n = firstWithTwoVersions - 1; n < 9; ++n)
        engineRaw[n] = apvts.getRawParameterValue ("fx" + juce::String (n + 1) + "_engine");
    for (int i = 0; i < numG2Params; ++i)
    {
        g2Raw[i] = apvts.getRawParameterValue (g2Ids[i]);
        jassert (g2Raw[i] != nullptr);
    }
    for (int n = 0; n < 9; ++n)
    {
        sweepRaw[n][0] = apvts.getRawParameterValue ("fx" + juce::String (n + 1) + "_sweep_shape");
        sweepRaw[n][1] = apvts.getRawParameterValue ("fx" + juce::String (n + 1) + "_sweep_amt");
    }
    masterSweepRaw[0] = apvts.getRawParameterValue ("master_sweep_shape");
    masterSweepRaw[1] = apvts.getRawParameterValue ("master_sweep_amt");
    masterVolumeRaw = apvts.getRawParameterValue ("master_volume");

    // Pattern system wiring
    patternParam = dynamic_cast<juce::AudioParameterChoice*> (apvts.getParameter ("pattern_select"));
    lengthParam = apvts.getParameter ("seq_length");
    lengthRaw = apvts.getRawParameterValue ("seq_length");
    swingRaw = apvts.getRawParameterValue ("seq_swing");
    stretchSpeedRaw = apvts.getRawParameterValue ("fx_stretch_speed");
    jassert (patternParam != nullptr && lengthParam != nullptr);

    modeRaw = apvts.getRawParameterValue ("seq_mode");
    jassert (modeRaw != nullptr);
    apvts.addParameterListener ("seq_length", this);
    apvts.addParameterListener ("pattern_select", this);

    // Bank 1 starts with the demo pattern; the rest start empty.
    static const std::vector<int> demo { 0, 0, 3, 0, 7, 0, 3, 10, 0, 6, 0, 4, 3, 0, 9, 1 };
    const juce::ScopedLock sl (stateLock);
    patternLengths.fill (16);
    patternRegions[0] = glitch::regionsFromCells (demo, 16, true);
    publishSong();
    publishLoop();
}

// ---------------------------------------------------------------------------
// Pattern system
// ---------------------------------------------------------------------------
juce::ValueTree OpenGlitchAudioProcessor::patternsToTree() const
{
    const juce::ScopedLock sl (stateLock);
    juce::ValueTree tree ("PATTERNS");
    tree.setProperty ("format", 2, nullptr);
    for (int slot = 0; slot < numPatterns; ++slot)
    {
        juce::ValueTree pattern ("PATTERN");
        pattern.setProperty ("index", slot, nullptr);
        pattern.setProperty ("length", patternLengths[(size_t) slot], nullptr);
        pattern.setProperty ("regions", glitch::regionsToString (patternRegions[(size_t) slot]), nullptr);
        tree.appendChild (pattern, nullptr);
    }
    return tree;
}

void OpenGlitchAudioProcessor::storePatternLength (int slot)
{
    const juce::ScopedLock sl (stateLock);
    if (slot >= 0 && slot < numPatterns)
        patternLengths[(size_t) slot] = juce::jlimit (1, maxLoopSteps, (int) std::lround (lengthRaw->load()));
}

void OpenGlitchAudioProcessor::loadPattern (int slot)
{
    // Swap the bank in under the lock, then set the length parameter outside
    // it: setting parameters calls into the host and must not hold stateLock.
    int length = 16;
    {
        const juce::ScopedLock sl (stateLock);
        publishLoop();
        regionsVersion.fetch_add (1, std::memory_order_relaxed);
        length = patternLengths[(size_t) juce::jlimit (0, numPatterns - 1, slot)];
    }
    const juce::ScopedValueSetter<bool> loading (loadingPattern, true);
    lengthParam->setValueNotifyingHost (lengthParam->convertTo0to1 ((float) length));
}

// A musically weighted random run of step values: ~45% rests keep it
// musical; the rest is any of the nine effects, sometimes tied into a longer
// span like the original's wide blocks. With fill there are no rests: every
// step is an effect (or ties one on), so the roll leaves no dry gaps.
static std::vector<int> rollSteps (juce::Random& rng, int count, bool fill = false)
{
    std::vector<int> values ((size_t) count, 0);
    int previous = 0;
    for (auto& v : values)
    {
        int effect = ! fill && rng.nextFloat() < 0.45f ? 0 : rng.nextInt ({ 1, 10 });
        if (previous != 0 && effect != 0 && rng.nextFloat() < 0.3f)
            effect = 10;
        v = effect;
        previous = effect;
    }
    return values;
}

// Rolls [from, to) on the timeline's snap grid, counted from each bar line
// as edits are: one roll per grid cell, Ties merging cells into longer
// regions (across bar lines too). A bar the grid doesn't divide evenly ends
// on a shorter cell. Off rolls 16ths. At 1/16 this rolls exactly the cells
// a plain 16th roll would, so seeded rolls are unchanged there.
static glitch::RegionList rollRegions (juce::Random& rng, std::int32_t from, std::int32_t to,
                                       std::int32_t barTicks, glitch::Snap snap, bool fill)
{
    const int cell = snap == glitch::Snap::off ? glitch::ticksPerSixteenth : glitch::snapTicks (snap);
    std::vector<std::int32_t> edges;
    for (auto bar = from; bar < to; bar += barTicks)
        for (auto t = bar; t < std::min (bar + barTicks, to); t += cell)
            edges.push_back (t);
    if (edges.empty())
        return {};
    edges.push_back (to);

    const auto values = rollSteps (rng, (int) edges.size() - 1, fill); // never opens on a Tie
    glitch::RegionList out;
    for (size_t i = 0; i < values.size();)
    {
        if (! glitch::isEffect (values[i]))
        {
            ++i;
            continue;
        }
        auto end = i + 1;
        while (end < values.size() && values[end] == glitch::tieValue)
            ++end;
        out.push_back ({ edges[i], edges[end] - edges[i], (std::int8_t) values[i], false });
        i = end;
    }
    return out;
}

// Seed > 0 gives reproducible dice rolls, advancing per press like the original.
static juce::Random makeSeededRng (std::atomic<float>* seedRaw, int& pressCount)
{
    const int seed = (int) std::lround (seedRaw->load());
    if (seed > 0)
        return juce::Random ((juce::int64) seed * 1000 + pressCount++);
    return juce::Random (juce::Random::getSystemRandom().nextInt64());
}

void OpenGlitchAudioProcessor::randomizeFxKnobs()
{
    auto rng = makeSeededRng (seedRaw, dicePressCount);

    juce::StringArray ids { "fx_mod_sync",
                            "fx_stretch_speed" };
    static const char* const postIds[] = { "post_mode", "post_freq", "pan", "mix", "gain" };
    for (int n = 1; n <= 9; ++n)
        for (auto* s : postIds)
            ids.add ("fx" + juce::String (n) + "_" + s);
    // Both versions of an effect roll; which one plays is left alone.
    for (auto* id : g2Ids)
        ids.add (id);
    // The Retrigger's link stays as it is, and keeps its two lengths equal.
    const bool linked = g2Raw[retrigLink]->load() > 0.5f;
    ids.removeString (g2Ids[retrigLink]);
    if (linked)
        ids.removeString (g2Ids[retrigEnd]);

    for (const auto& id : ids)
    {
        auto* p = apvts.getParameter (id);
        jassert (p != nullptr);
        float v = rng.nextFloat();
        if (id.endsWith ("_gain"))
            v = 0.4f + v * 0.35f; // 0.8x..1.5x — never silence a step
        else if (id.endsWith ("_mix"))
            v = 0.5f + v * 0.5f;
        p->setValueNotifyingHost (v);
    }
    if (linked)
        apvts.getParameter (g2Ids[retrigEnd])->setValueNotifyingHost (apvts.getParameter (g2Ids[retrigStart])->getValue());
}

void OpenGlitchAudioProcessor::loadTemplate (int templateIndex)
{
    // Factory patterns in the spirit of the original's Templates row.
    static const int templates[4][16] = {
        { 3, 0, 0, 0, 3, 0, 3, 10, 3, 0, 0, 3, 3, 10, 10, 10 },  // stutter
        { 7, 0, 7, 0, 3, 10, 3, 10, 3, 3, 3, 3, 9, 10, 1, 10 },  // buildup
        { 9, 10, 10, 10, 1, 10, 0, 0, 9, 10, 10, 10, 5, 10, 6, 0 }, // halftime wreck
        { 2, 10, 10, 10, 8, 10, 10, 10, 5, 10, 10, 10, 9, 10, 10, 10 }, // ambient smear
    };
    if (templateIndex < 0 || templateIndex > 3)
        return;

    {
        const juce::ScopedValueSetter<bool> loading (loadingPattern, true);
        lengthParam->setValueNotifyingHost (lengthParam->convertTo0to1 (16.0f));
    }
    storePatternLength (activeSlot);
    setLoopCells (std::vector<int> (std::begin (templates[templateIndex]), std::end (templates[templateIndex])));
}

void OpenGlitchAudioProcessor::shiftActivePattern (int direction)
{
    // Rotate the pattern by a 16th within its length, tick by tick so regions
    // between grid lines keep their places. What wraps past the end carries
    // on from the start (a continuation); anything past the length stays put.
    const int length = juce::jlimit (1, maxLoopSteps, (int) std::lround (lengthRaw->load()));
    const int span = length * glitch::ticksPerSixteenth;
    const auto ticks = glitch::cellsFromRegions (getLoopRegions(), (size_t) loopTickLimit, 1);
    auto rotated = ticks;
    const int by = direction * glitch::ticksPerSixteenth;
    for (int i = 0; i < span; ++i)
        rotated[(size_t) i] = ticks[(size_t) (((i - by) % span + span) % span)];
    setLoopRegions (glitch::regionsFromCells (rotated, span, true, 1));
}

void OpenGlitchAudioProcessor::randomizeActivePattern (bool fill)
{
    auto rng = makeSeededRng (seedRaw, dicePressCount);
    // Every bar the pattern reaches into gets rolled; the rest stays.
    const int length = juce::jlimit (1, maxLoopSteps, (int) std::lround (lengthRaw->load()));
    const int bar = getSixteenthsPerBar();
    const int steps = juce::jmin (maxLoopSteps, (length + bar - 1) / bar * bar);
    constexpr int T = glitch::ticksPerSixteenth;
    auto regions = getLoopRegions();
    glitch::replaceRange (regions, 0, steps * T,
                          rollRegions (rng, 0, steps * T, bar * T, getTimelineSnap(), fill));
    setLoopRegions (regions);
}

// ---------------------------------------------------------------------------
// The arrangement: region lists and their snapshots
// ---------------------------------------------------------------------------
void OpenGlitchAudioProcessor::publishSong()
{
    songBuffer.back().assign (songRegions);
    songBuffer.publish();
}

void OpenGlitchAudioProcessor::publishLoop()
{
    loopBuffer.back().assign (patternRegions[(size_t) juce::jlimit (0, numPatterns - 1, activeSlot)]);
    loopBuffer.publish();
}

glitch::RegionList OpenGlitchAudioProcessor::getSongRegions() const
{
    const juce::ScopedLock sl (stateLock);
    return songRegions;
}

void OpenGlitchAudioProcessor::setSongRegions (glitch::RegionList regions)
{
    glitch::normalise (regions, songTickLimit);
    if ((int) regions.size() > SongSnapshot::capacity)
        regions.resize ((size_t) SongSnapshot::capacity);
    for (auto& r : regions)
        r.continuation = false; // the song doesn't wrap
    bool recorded = false;
    {
        const juce::ScopedLock sl (stateLock);
        if (gestureDepth == 0 && regions != songRegions)
            recorded = recordStep (-1, songRegions);
        songRegions = std::move (regions);
        publishSong();
        regionsVersion.fetch_add (1, std::memory_order_relaxed);
    }
    if (recorded)
        notifyHostOfEdit();
}

glitch::RegionList OpenGlitchAudioProcessor::getLoopRegions() const
{
    const juce::ScopedLock sl (stateLock);
    return patternRegions[(size_t) juce::jlimit (0, numPatterns - 1, activeSlot)];
}

void OpenGlitchAudioProcessor::setLoopRegions (glitch::RegionList regions)
{
    glitch::normalise (regions, loopTickLimit);
    if ((int) regions.size() > LoopSnapshot::capacity)
        regions.resize ((size_t) LoopSnapshot::capacity);
    for (size_t i = 0; i < regions.size(); ++i)
        regions[i].continuation = regions[i].continuation && i == 0 && regions[i].start == 0;
    bool recorded = false;
    {
        const juce::ScopedLock sl (stateLock);
        const int slot = juce::jlimit (0, numPatterns - 1, activeSlot);
        auto& bank = patternRegions[(size_t) slot];
        if (gestureDepth == 0 && regions != bank)
            recorded = recordStep (slot, bank);
        bank = std::move (regions);
        publishLoop();
        regionsVersion.fetch_add (1, std::memory_order_relaxed);
    }
    if (recorded)
        notifyHostOfEdit();
}

// ---------------------------------------------------------------------------
// Undo history
// ---------------------------------------------------------------------------
glitch::RegionList& OpenGlitchAudioProcessor::regionsFor (int target)
{
    return target < 0 ? songRegions : patternRegions[(size_t) juce::jlimit (0, numPatterns - 1, target)];
}

bool OpenGlitchAudioProcessor::recordStep (int target, glitch::RegionList before)
{
    redoSteps.clear();
    undoSteps.push_back ({ target, std::move (before) });
    while ((int) undoSteps.size() > maxUndoSteps)
        undoSteps.pop_front();
    return true;
}

void OpenGlitchAudioProcessor::notifyHostOfEdit()
{
    // Region edits aren't parameters, so without this the host never learns
    // the session changed (no "save changes?" prompt, no undo point of its own).
    updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged (true));
}

void OpenGlitchAudioProcessor::beginUndoGesture()
{
    const juce::ScopedLock sl (stateLock);
    if (gestureDepth++ == 0)
    {
        gestureTarget = isSongMode() ? -1 : juce::jlimit (0, numPatterns - 1, activeSlot);
        gestureBefore = regionsFor (gestureTarget);
    }
}

void OpenGlitchAudioProcessor::endUndoGesture()
{
    bool recorded = false;
    {
        const juce::ScopedLock sl (stateLock);
        if (gestureDepth == 0 || --gestureDepth > 0)
            return;
        if (gestureBefore != regionsFor (gestureTarget))
            recorded = recordStep (gestureTarget, std::move (gestureBefore));
        gestureBefore = {};
    }
    if (recorded)
        notifyHostOfEdit();
}

bool OpenGlitchAudioProcessor::canUndo() const
{
    const juce::ScopedLock sl (stateLock);
    return ! undoSteps.empty();
}

bool OpenGlitchAudioProcessor::canRedo() const
{
    const juce::ScopedLock sl (stateLock);
    return ! redoSteps.empty();
}

void OpenGlitchAudioProcessor::undo() { applyHistory (true); }
void OpenGlitchAudioProcessor::redo() { applyHistory (false); }

void OpenGlitchAudioProcessor::applyHistory (bool isUndo)
{
    int target = -1;
    {
        const juce::ScopedLock sl (stateLock);
        auto& from = isUndo ? undoSteps : redoSteps;
        auto& to = isUndo ? redoSteps : undoSteps;
        if (from.empty() || gestureDepth > 0)
            return;
        auto step = std::move (from.back());
        from.pop_back();
        target = step.target;
        auto& list = regionsFor (target);
        to.push_back ({ target, list });
        while ((int) to.size() > maxUndoSteps)
            to.pop_front();
        list = std::move (step.regions);
        if (target < 0)
            publishSong();
        else if (target == activeSlot)
            publishLoop();
        regionsVersion.fetch_add (1, std::memory_order_relaxed);
    }

    // Show what changed: the mode it belongs to, and its bank. Parameters are
    // set outside the lock (they call into the host).
    const bool wantSong = target < 0;
    if (wantSong != isSongMode())
        if (auto* mode = apvts.getParameter ("seq_mode"))
            mode->setValueNotifyingHost (wantSong ? 1.0f : 0.0f);
    if (! wantSong && target != activeSlot)
    {
        // Switch now rather than on the async update, so the bank is on
        // screen (and playing) as soon as this returns. A pending length
        // edit belongs to the bank being left.
        if (patternEdited.exchange (false))
            storePatternLength (activeSlot);
        patternParam->setValueNotifyingHost (patternParam->convertTo0to1 ((float) target));
        {
            const juce::ScopedLock sl (stateLock);
            activeSlot = target;
        }
        loadPattern (target);
    }
    notifyHostOfEdit();
}

int OpenGlitchAudioProcessor::getSongCell (int cell) const
{
    if (cell < 0 || cell >= songCells)
        return 0;
    const juce::ScopedLock sl (stateLock);
    const int idx = glitch::regionIndexAt (songRegions, (std::int64_t) cell * glitch::ticksPerSixteenth);
    if (idx < 0)
        return 0;
    const auto& r = songRegions[(size_t) idx];
    return r.start / glitch::ticksPerSixteenth == cell ? (int) r.effect : tieValue;
}

std::vector<int> OpenGlitchAudioProcessor::getSongCells() const
{
    const juce::ScopedLock sl (stateLock);
    return glitch::cellsFromRegions (songRegions, (size_t) songCells);
}

void OpenGlitchAudioProcessor::writeSongCells (int firstCell, const std::vector<int>& values)
{
    const int first = juce::jmax (0, firstCell);
    const int last = juce::jmin (songCells - 1, firstCell + (int) values.size() - 1);
    if (last < first)
        return;

    // Only the cells written change: regions elsewhere (on or off the grid)
    // keep exactly where they are. Leading Ties continue the region that
    // reaches the first cell, as they would in a cell grid.
    constexpr int T = glitch::ticksPerSixteenth;
    std::vector<int> written ((size_t) (last - first + 1));
    for (int c = first; c <= last; ++c)
        written[(size_t) (c - first)] = juce::jlimit (0, tieValue, values[(size_t) (c - firstCell)]);
    int lead = 0;
    while (lead < (int) written.size() && written[(size_t) lead] == tieValue)
        ++lead;
    auto inside = glitch::regionsFromCells (written, 0);
    for (auto& r : inside)
        r.start += first * T;

    glitch::RegionList regions;
    {
        const juce::ScopedLock sl (stateLock);
        regions = songRegions;
    }
    const int continued = lead > 0 ? glitch::regionIndexAt (regions, (std::int64_t) first * T - 1) : -1;
    glitch::replaceRange (regions, first * T, (last + 1) * T, inside);
    if (continued >= 0)
        regions[(size_t) continued].length = first * T + lead * T - regions[(size_t) continued].start;
    setSongRegions (std::move (regions)); // swaps the whole list in under the lock
}

void OpenGlitchAudioProcessor::clearSongBars (int firstBar, int numBars)
{
    const int bar = getSixteenthsPerBar();
    writeSongCells (firstBar * bar, std::vector<int> ((size_t) (juce::jmax (0, numBars) * bar), 0));
}

void OpenGlitchAudioProcessor::randomizeSongBars (int firstBar, int numBars, bool fill)
{
    auto rng = makeSeededRng (seedRaw, dicePressCount);
    constexpr int T = glitch::ticksPerSixteenth;
    const int bar = getSixteenthsPerBar() * T;
    const std::int32_t from = juce::jmax (0, firstBar) * bar;
    const std::int32_t to = juce::jmin (songCells * T, (firstBar + juce::jmax (0, numBars)) * bar);
    if (to <= from)
        return;

    // A roll never continues whatever came before it: regions reaching in
    // from outside are cut at the edges.
    const auto rolled = rollRegions (rng, from, to, bar, getTimelineSnap(), fill);
    glitch::RegionList regions;
    {
        const juce::ScopedLock sl (stateLock);
        regions = songRegions;
    }
    glitch::replaceRange (regions, from, to, rolled);
    setSongRegions (std::move (regions)); // swaps the whole list in under the lock
}

glitch::Meter OpenGlitchAudioProcessor::getMeter() const noexcept
{
    const int host = hostMeter.load (std::memory_order_relaxed);
    return host != 0 ? glitch::unpackMeter (host) : getManualMeter();
}

void OpenGlitchAudioProcessor::setManualMeter (glitch::Meter m) noexcept
{
    if (glitch::isSupported (m))
        manualMeter.store (glitch::packMeter (m), std::memory_order_relaxed);
}

std::int32_t OpenGlitchAudioProcessor::getMaxRegionTicks (int effect) const noexcept
{
    return regionLimit (effect, (double) displayBpm.load (std::memory_order_relaxed));
}

std::vector<int> OpenGlitchAudioProcessor::getLoopCells() const
{
    return glitch::cellsFromRegions (getLoopRegions(), (size_t) maxLoopSteps);
}

void OpenGlitchAudioProcessor::setLoopCells (const std::vector<int>& cells)
{
    auto padded = cells;
    padded.resize ((size_t) maxLoopSteps, 0);
    const int length = juce::jlimit (1, maxLoopSteps, (int) std::lround (lengthRaw->load()));
    setLoopRegions (glitch::regionsFromCells (padded, length, true));
}

void OpenGlitchAudioProcessor::copyActivePatternTo (int slot)
{
    if (slot < 0 || slot >= numPatterns)
        return;
    bool recorded = false;
    {
        const juce::ScopedLock sl (stateLock);
        auto& dest = patternRegions[(size_t) slot];
        const auto& source = patternRegions[(size_t) activeSlot];
        if (gestureDepth == 0 && dest != source)
            recorded = recordStep (slot, dest);
        dest = source;
        patternLengths[(size_t) slot] = juce::jlimit (1, maxLoopSteps, (int) std::lround (lengthRaw->load()));
    }
    patternParam->setValueNotifyingHost (patternParam->convertTo0to1 ((float) slot));
    if (recorded)
        notifyHostOfEdit();
}

void OpenGlitchAudioProcessor::parameterChanged (const juce::String& parameterID, float)
{
    if (loadingPattern)
        return;
    if (parameterID == "pattern_select")
        patternSelected.store (true);
    else
        patternEdited.store (true); // the length: recorded into the active bank
    triggerAsyncUpdate();
}

void OpenGlitchAudioProcessor::handleAsyncUpdate()
{
    if (patternEdited.exchange (false))
        storePatternLength (activeSlot);

    const int midiSlot = pendingMidiPattern.exchange (-1);
    if (midiSlot >= 0)
        patternParam->setValueNotifyingHost (patternParam->convertTo0to1 ((float) midiSlot));

    if (patternSelected.exchange (false) || midiSlot >= 0)
    {
        const int slot = patternParam->getIndex();
        if (slot != activeSlot)
        {
            {
                const juce::ScopedLock sl (stateLock);
                activeSlot = slot;
            }
            loadPattern (slot);
        }
    }
}

void OpenGlitchAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    // The default 2KB input queue overflows on the first block (defaults +
    // full APVTS push + transport all land before the first process call),
    // silently dropping the later messages. 32KB gives ample headroom.
    activePostEffect = 0;
    std::fill (std::begin (lastSentPost), std::end (lastSentPost),
               std::numeric_limits<float>::quiet_NaN());
    heavy.reset (hv_OpenGlitch_new_with_options (sampleRate, 10, 32, 2));
    hv_setUserData (heavy.get(), this);
    hv_setSendHook (heavy.get(), heavySendHook);

    // Heavy only stores parameter defaults as metadata; the wrapper must push
    // them into the graph or receivers like host_playing stay at zero.
    const int numParams = hv_getParameterInfo (heavy.get(), 0, nullptr);
    for (int i = 0; i < numParams; ++i)
    {
        HvParameterInfo info;
        if (hv_getParameterInfo (heavy.get(), i, &info) > 0
            && info.type == HV_PARAM_TYPE_PARAMETER_IN
            && info.hash != HV_OPENGLITCH_PARAM_IN_HOST_PLAYING) // transport logic owns this;
                                                                 // a default of 1 would briefly
                                                                 // start the metro when hosted
        {
            hv_sendFloatToReceiver (heavy.get(), info.hash, info.defaultVal);
        }
    }

    // Seed 0 means "surprise me": hand the Pd randoms a fresh session seed so
    // unseeded runs don't replay Heavy's deterministic LCG state. The APVTS
    // resend below pushes the stored 0, which the patch-side [moses 1] discards.
    if (seedRaw != nullptr && (int) seedRaw->load() == 0)
        hv_sendFloatToReceiver (heavy.get(), hv_stringToHash ("seq_seed"),
                                (float) (1 + juce::Random::getSystemRandom().nextInt (999)));

    // Force a full resend of the real parameter state on the first block.
    for (auto& link : paramLinks)
        link.lastSent = std::numeric_limits<float>::quiet_NaN();

    g2.prepare (sampleRate);
    activeEffect = 0;
    activeIsG2 = false;
    lastSeed = -1;

    hostSyncActive = -1;
    standalonePpq = 0.0;
    lastSentBpm = 0.0;
    wasPlaying = false;
    resetScheduler();
    playheadStep.store (-1, std::memory_order_relaxed);

    for (int b = 0; b < loopScopeBins; ++b)
    {
        scopeIn[(size_t) b].store (0.0f, std::memory_order_relaxed);
        scopeOut[(size_t) b].store (0.0f, std::memory_order_relaxed);
    }
    scopeBin = -1;
    scopeTarget = -1;
    blockRunning = false;
    songSixteenth.store (-1.0, std::memory_order_relaxed);

    ensureScratch (samplesPerBlock);
}

void OpenGlitchAudioProcessor::ensureScratch (int numSamples)
{
    if (numSamples <= scratchCapacity)
        return;

    const int channelLength = (numSamples + 7) & ~7; // keep each channel a SIMD multiple
    scratchAllocation.malloc ((size_t) channelLength * 6 + 8);
    auto* base = reinterpret_cast<float*> (
        (reinterpret_cast<std::uintptr_t> (scratchAllocation.get()) + 31u) & ~std::uintptr_t (31));
    for (int i = 0; i < 6; ++i)
        scratch[i] = base + (size_t) i * (size_t) channelLength;
    scratchCapacity = numSamples;
}

void OpenGlitchAudioProcessor::releaseResources()
{
    heavy.reset();
}

bool OpenGlitchAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    // The Heavy context is fixed stereo internally; the wrapper adapts mono
    // hosts (duplicate in, average out). Fanning stereo down to mono is the
    // only combination refused.
    const auto in = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    const auto mono = juce::AudioChannelSet::mono();
    const auto stereo = juce::AudioChannelSet::stereo();

    if ((in != mono && in != stereo) || (out != mono && out != stereo))
        return false;
    return ! (in == stereo && out == mono);
}

void OpenGlitchAudioProcessor::heavySendHook (HeavyContextInterface* context, const char*,
                                              hv_uint32_t sendHash, const HvMessage* msg)
{
    if (sendHash == HV_OPENGLITCH_PARAM_OUT_PLAYHEAD)
        if (auto* self = static_cast<OpenGlitchAudioProcessor*> (hv_getUserData (context)))
        {
            // host_tick indices from 16 up carry their own step value (see
            // sendSpanAndTick); the playhead echoes them offset by 16.
            const int index = (int) hv_msg_getFloat (msg, 0);
            self->playheadStep.store (index >= 16 ? index - 16 : index, std::memory_order_relaxed);
        }
}

void OpenGlitchAudioProcessor::updateLfos (int numSamples)
{
    std::fill (std::begin (modContrib), std::end (modContrib), 0.0f);

    const double sr = getSampleRate();
    if (sr <= 0.0)
        return;

    double bpm = (double) displayBpm.load (std::memory_order_relaxed);
    double ppq = 0.0;
    bool hosted = false, playing = false;
    if (auto* hostPlayHead = getPlayHead())
    {
        if (auto pos = hostPlayHead->getPosition())
        {
            bpm = pos->getBpm().orFallback (120.0);
            playing = pos->getIsPlaying();
            if (auto p = pos->getPpqPosition())
            {
                hosted = true;
                ppq = *p;
            }
        }
    }

    const double blockSeconds = (double) numSamples / sr;
    const double sixteenthHz = bpm * 4.0 / 60.0;
    const bool lock = hosted && playing; // ppq-lock keeps synced LFOs bar-aligned
    auto nextRandom = [this] { return lfoRng.nextDouble() * 2.0 - 1.0; };
    auto intOf = [] (std::atomic<float>* raw) { return (int) std::lround (raw->load()); };

    // LFO 2 first: its output may steer LFO 1 (the derivative behaviour).
    const double bar = (double) getSixteenthsPerBar(); // the "bar" rates follow the meter
    const double steps2 = lfo::stepsPerCycle (intOf (lfoRaw[1][1]), bar);
    const double v2 = lfo::advance (lfoStates[1], intOf (lfoRaw[1][0]), sixteenthHz / steps2,
                                    (double) lfoRaw[1][2]->load(), blockSeconds,
                                    lock, ppq * 4.0 / steps2, nextRandom);

    const int target2 = intOf (lfoRaw[1][3]);
    double rateFactor = 1.0, depthScale = 1.0;
    if (target2 == lfo::lfo1Rate)
        rateFactor = std::exp2 (2.0 * v2); // +/- 2 octaves of LFO-rate FM
    else if (target2 == lfo::lfo1Depth)
        depthScale = std::clamp (1.0 + v2, 0.0, 2.0);
    else if (target2 > lfo::off && target2 < lfo::lfo1Rate)
        modContrib[target2] += (float) v2;

    const double steps1 = lfo::stepsPerCycle (intOf (lfoRaw[0][1]), bar);
    const double depth1 = std::clamp ((double) lfoRaw[0][2]->load() * depthScale, 0.0, 1.0);
    const double v1 = lfo::advance (lfoStates[0], intOf (lfoRaw[0][0]),
                                    sixteenthHz / steps1 * rateFactor, depth1, blockSeconds,
                                    lock && juce::exactlyEqual (rateFactor, 1.0),
                                    ppq * 4.0 / steps1, nextRandom);

    const int target1 = intOf (lfoRaw[0][3]);
    if (target1 > lfo::off && target1 < lfo::lfo1Rate)
        modContrib[target1] += (float) v1;

    // Filter sweep envelopes: phase within the current step/span.
    {
        const double g16 = hosted ? ppq * 4.0 : standalonePpq * 4.0;
        const bool sweeping = playing || ! hosted;
        const double phase = sweepSpanLength > 0
            ? (g16 - sweepSpanStart) / sweepSpanLength
            : 0.0;
        auto factorFor = [&] (std::atomic<float>* shapeRaw, float amount)
        {
            if (! sweeping)
                return 1.0f;
            const int shape = (int) std::lround (shapeRaw->load (std::memory_order_relaxed));
            if (shape == lfo::sweepOff)
                return 1.0f;
            return (float) std::exp2 ((double) amount * lfo::sweepValue (shape, phase));
        };
        masterSweepFactor = factorFor (masterSweepRaw[0], modulate (lfo::masterSweep, masterSweepRaw[1]->load (std::memory_order_relaxed)));
        postSweepFactor = activePostEffect >= 1
            ? factorFor (sweepRaw[activePostEffect - 1][0], outputKnob (activePostEffect, lfo::outSweep))
            : 1.0f;
    }

    lfoPhaseA[0].store ((float) lfoStates[0].phase, std::memory_order_relaxed);
    lfoPhaseA[1].store ((float) lfoStates[1].phase, std::memory_order_relaxed);
    lfoValueA[0].store ((float) v1, std::memory_order_relaxed);
    lfoValueA[1].store ((float) v2, std::memory_order_relaxed);
}

void OpenGlitchAudioProcessor::updateG2Settings()
{
    const int seed = (int) std::lround (seedRaw->load (std::memory_order_relaxed));
    if (seed != lastSeed)
    {
        lastSeed = seed;
        const int s = seed > 0 ? seed : 1 + juce::Random::getSystemRandom().nextInt (1 << 20);
        chaosRng.setSeed (s);
        g2.seed ((std::uint32_t) s);
    }

    auto value = [this] (G2Param p) { return (double) g2Raw[p]->load (std::memory_order_relaxed); };
    auto index = [&] (G2Param p) { return (int) std::lround (value (p)); };
    auto beats = [&] (G2Param p, const glitch2::NoteList& notes)
    {
        return notes[(size_t) juce::jlimit (0, (int) notes.size() - 1, index (p))].beats;
    };
    auto modulated = [&] (G2Param p, lfo::Target target) { return (double) modulate (target, (float) value (p)); };
    // Between half and double, but no longer or shorter than the knob goes.
    auto modulatedBeats = [&] (G2Param p, const glitch2::NoteList& notes, lfo::Target target)
    {
        const double b = beats (p, notes);
        if (juce::exactlyEqual (modContrib[target], 0.0f))
            return b;
        const double moved = b * lfo::lengthFactor ((double) modContrib[target]);
        if (b < 0.0) // a share of the region
            return juce::jmax (-1.0, moved);
        double longest = 0.0;
        for (const auto& n : notes)
            longest = juce::jmax (longest, n.beats);
        return juce::jlimit (notes.back().beats, longest, moved);
    };

    auto& s = g2Settings;
    s.tapeDown = modulatedBeats (tapeDown, glitch2::tapeNotes(), lfo::tapeDown);
    s.tapeUp = modulatedBeats (tapeUp, glitch2::tapeNotes(), lfo::tapeUp);
    s.tapeMode = index (tapeMode);
    s.modFreq = modulated (modFreq, lfo::modFreq);
    // Mod Sync replaces the Hz knob with a division of the tempo.
    const int sync = juce::jlimit (0, 5, (int) std::lround (modSyncRaw->load (std::memory_order_relaxed)));
    if (sync > 0)
    {
        const double sixteenths[] = { 0.0, 1.0, 2.0, 4.0, 8.0, (double) getSixteenthsPerBar() };
        const double hz = juce::jmax (1.0, (double) displayBpm.load (std::memory_order_relaxed)) / 15.0 / sixteenths[sync];
        s.modFreq = juce::jmin (5000.0, hz * std::exp2 (3.0 * (double) modContrib[lfo::modFreq]));
    }
    s.modDepth = modulated (modDepth, lfo::modDepth);
    s.modOsc = modulated (modOsc, lfo::modOsc);
    s.modFm = modulated (modFm, lfo::modFm);
    s.modAttack = modulated (modAttack, lfo::modAttack);
    s.modRelease = modulated (modRelease, lfo::modRelease);
    s.modSpread = modulated (modSpread, lfo::modSpread);
    s.retrigStart = modulatedBeats (retrigStart, glitch2::retrigNotes(), lfo::retrigInitial);
    s.retrigEnd = index (retrigLink) == 1 ? s.retrigStart
                                          : modulatedBeats (retrigEnd, glitch2::retrigNotes(), lfo::retrigFinal);
    s.retrigPitch = modulate (lfo::retrigPitch, (float) std::exp2 (value (retrigPitch) / 12.0));
    s.retrigGlide = modulated (retrigGlide, lfo::retrigGlide);
    s.retrigDecay = modulated (retrigDecay, lfo::retrigDecay);
    s.shufSize = modulatedBeats (shufSize, glitch2::stepNotes(), lfo::shuffleSize);
    s.shufRange = modulated (shufRange, lfo::shuffleRange);
    s.shufReverse = modulated (shufReverse, lfo::shuffleReverse);
    s.revLength = modulatedBeats (revLength, glitch2::reverseNotes(), lfo::reverseLength);
    s.revBounce = index (revBounce) == 1;
    s.lofiFreq = modulated (lofiFreq, lfo::crushFreq);
    s.lofiBits = modulated (lofiBits, lfo::crushBits);
    s.lofiUnsigned = index (lofiType) == 1;
    s.lofiFm = modulated (lofiFm, lfo::crushFm);
    s.lofiAttack = modulated (lofiAttack, lfo::crushAttack);
    s.lofiRelease = modulated (lofiRelease, lfo::crushRelease);
    s.gateStep = modulatedBeats (gateStep, glitch2::gateNotes(), lfo::gateStep);
    s.gateSmooth = modulated (gateSmooth, lfo::gateSmooth);
    s.gateDuty = modulated (gateDuty, lfo::gateDuty);
    s.delayTime = modulatedBeats (delayTime, glitch2::stepNotes(), lfo::delayTime);
    s.delayFeedback = modulated (delayFeedback, lfo::delayFeedback);
    s.strSpeed = modulated (strSpeed, lfo::stretchSpeed);
    s.strGrain = value (strGrain);
    s.strSmooth = value (strSmooth);
    s.strJitter = value (strJitter);
    s.strGm = value (strGm);
    s.strAttack = value (strAttack);
    s.strRelease = value (strRelease);

    for (int n = 1; n <= 9; ++n)
    {
        auto& strip = s.strip[(size_t) n];
        strip.filter = (int) std::lround (postRaw[n - 1][0]->load (std::memory_order_relaxed));
        strip.freq = juce::jlimit (100.0, 20000.0, (double) outputKnob (n, lfo::outFreq) * (n == activePostEffect ? (double) postSweepFactor : 1.0));
        strip.pan = outputKnob (n, lfo::outPan);
        strip.mix = outputKnob (n, lfo::outMix);
        strip.gain = outputKnob (n, lfo::outGain);
    }
}

std::int32_t OpenGlitchAudioProcessor::regionLimit (int effect, double bpm) const noexcept
{
    // Glitch 2's tape is as long as its recording, and the Reverser reads back
    // twice its region; the other effects reuse what they have.
    if (usesGlitch2 (effect))
        return effect == 1 || effect == 5 || effect == 9
            ? (std::int32_t) (glitch2::tapeSeconds * 1000.0 / (15000.0 / juce::jmax (1.0, bpm)) * glitch::ticksPerSixteenth)
            : 0;
    return glitch::maxRegionTicks (effect, bpm, (double) stretchSpeedRaw->load (std::memory_order_relaxed));
}

void OpenGlitchAudioProcessor::pushPostParameters()
{
    // Live knob tweaks of the currently sounding effect stream immediately.
    if (activePostEffect < 1 || activeIsG2) // the Glitch 2 engine has its own strip
        return;
    for (int k = 0; k < 5; ++k)
    {
        float v = postKnob (activePostEffect, k);
        if (k == 0 && v > 3.5f)
            v = 0.0f; // the Pd strip has no bandstop
        if (k == 1) // filter freq rides the sweep envelope
            v = juce::jlimit (100.0f, 20000.0f, v * postSweepFactor);
        if (! juce::exactlyEqual (v, lastSentPost[k]))
            if (hv_sendFloatToReceiver (heavy.get(), postHash[k], v))
                lastSentPost[k] = v;
    }
}

void OpenGlitchAudioProcessor::pushChangedParameters()
{
    for (auto& link : paramLinks)
    {
        float v = link.value->load (std::memory_order_relaxed);

        if (link.modTarget == lfo::filterFreq)
            v *= masterSweepFactor; // sweep first; applyMod clamps to range

        v = modulate (link.modTarget, v);

        if (link.modTarget == lfo::chaos)
        {
            chaosNow = v;
            v = 0.0f; // the patch must not roll its own
        }

        if (! juce::exactlyEqual (v, link.lastSent)) // NaN sentinel compares unequal, forcing the first send
        {
            // Only mark as sent if the queue accepted it, so a full queue
            // means a retry next block instead of a silently stale receiver.
            if (hv_sendFloatToReceiver (heavy.get(), link.hash, v))
                link.lastSent = v;
        }
    }
}

void OpenGlitchAudioProcessor::sendTick (int stepIndex, double delayMs)
{
    static const hv_uint32_t hostTickHash = hv_stringToHash ("host_tick");
    if (hv_sendMessageToReceiverV (heavy.get(), hostTickHash, delayMs, "f", (double) stepIndex))
        diagTickCount.fetch_add (1, std::memory_order_relaxed);
}

void OpenGlitchAudioProcessor::resetScheduler() noexcept
{
    lastFiredGrid = std::numeric_limits<long long>::min();
    lastFiredPos = std::numeric_limits<long long>::min();
}

void OpenGlitchAudioProcessor::pushTransport (int numSamples)
{
    double bpm = 120.0;
    double ppq = 0.0;
    glitch::Meter reportedMeter { 0, 0 };
    bool playing = false;
    bool hosted = false;

    if (auto* hostPlayHead = getPlayHead())
    {
        if (auto pos = hostPlayHead->getPosition())
        {
            bpm = pos->getBpm().orFallback (120.0);
            playing = pos->getIsPlaying();
            if (auto p = pos->getPpqPosition())
            {
                hosted = true;
                ppq = *p;
            }
            if (auto ts = pos->getTimeSignature())
                reportedMeter = { ts->numerator, ts->denominator };
        }
    }
    // The host's meter wins when it reports one we can show; else the manual one.
    hostMeter.store (glitch::isSupported (reportedMeter) ? glitch::packMeter (reportedMeter) : 0,
                     std::memory_order_relaxed);

    diagTransport.store (hosted ? (playing ? hostedPlaying : hostedStopped) : standaloneClock,
                         std::memory_order_relaxed);

    // JUCE is the only clock: without a host timeline a virtual one free-runs,
    // so spans/swing/chaos behave identically hosted and standalone.
    if (! hosted)
    {
        playing = true;
        ppq = standalonePpq;
        if (const double sr = getSampleRate(); sr > 0.0)
            standalonePpq += (double) numSamples * bpm / (60.0 * sr);
    }

    {
        const double barPosition = ppq * 4.0 / getSixteenthsPerBar();
        diagBarPhase.store ((float) (barPosition - std::floor (barPosition)),
                            std::memory_order_relaxed);
    }

    if (hostSyncActive != 0)
    {
        // Only latch on success: a full queue means a retry next block.
        if (hv_sendFloatToReceiver (heavy.get(), HV_OPENGLITCH_PARAM_IN_HOST_PLAYING, 0.0f))
            hostSyncActive = 0;
    }

    displayBpm.store ((float) bpm, std::memory_order_relaxed);

    // Timeline view: where this block sits on the song's 16th grid.
    {
        const double sr = getSampleRate();
        blockRunning = playing && sr > 0.0 && bpm > 0.0;
        blockSongMode = isSongMode();
        blockSixteenth = ppq * 4.0;
        sixteenthsPerSample = blockRunning ? bpm * 4.0 / (60.0 * sr) : 0.0;
        songSixteenth.store (blockRunning ? blockSixteenth : -1.0, std::memory_order_relaxed);
    }

    // Effects derive slice lengths and ramp times from host_bpm.
    if (std::abs (bpm - lastSentBpm) > 0.001)
    {
        if (hv_sendFloatToReceiver (heavy.get(), HV_OPENGLITCH_PARAM_IN_HOST_BPM, (float) bpm))
            lastSentBpm = bpm;
    }

    // The newest arrangement the editor has published (no locks, no waiting).
    const auto& songSnap = songBuffer.acquire();
    const auto& loopSnap = loopBuffer.acquire();

    if (playing)
    {
        const double sr = getSampleRate();
        if (sr <= 0.0 || bpm <= 0.0)
            return; // a hostless/misconfigured caller must not unbound the tick loop
        if (! wasPlaying)
            g2.forget(); // the Shuffler shouldn't reach back past the start of playback

        // A mode switch re-fires the current 16th from the new source.
        const bool songMode = isSongMode();
        if (songMode != lastSongMode)
        {
            lastSongMode = songMode;
            resetScheduler();
        }

        // So does switching the version of the effect that is playing: A/B at once.
        if (activeEffect > 0 && usesGlitch2 (activeEffect) != activeIsG2)
        {
            activeEffect = 0;
            resetScheduler();
        }

        constexpr long long T = glitch::ticksPerSixteenth;
        const glitch::Region* regions = songMode ? songSnap.items.data() : loopSnap.items.data();
        const int regionCount = songMode ? songSnap.count : loopSnap.count;

        const double ppqEnd = ppq + (double) numSamples * bpm / (60.0 * sr);
        const auto length = (long long) juce::jlimit (1, maxLoopSteps, (int) std::lround (lengthRaw->load()));
        const long long loopTicks = length * T;
        const double swing = (double) swingRaw->load();
        const double swingMs = swing * 15000.0 / bpm; // fraction of a 16th
        auto stepOf = [length] (long long g) { return (int) (((g % length) + length) % length); };
        auto swingOf = [swingMs] (long long g) { return (g & 1) != 0 ? swingMs : 0.0; };

        // Where song 16th g sits in the regions: the loop pattern repeats,
        // the song plays once (and nothing sounds before its start).
        auto localTickOf = [&] (long long g) { return songMode ? g * T : (long long) stepOf (g) * T; };

        // A region's end as heard: loop regions stop at the pattern end, and
        // an effect that reads back recent audio stops at the longest region
        // it can play (the editor keeps regions within it, but a slower
        // tempo or a knob turned later can stretch one past it).
        std::array<long long, 10> maxTicks {};
        for (int fx = 1; fx <= 9; ++fx)
            maxTicks[(size_t) fx] = regionLimit (fx, bpm);
        auto heardEnd = [&] (const glitch::Region& r)
        {
            long long end = songMode ? (long long) r.end() : juce::jmin ((long long) r.end(), loopTicks);
            if (const long long most = maxTicks[(size_t) juce::jlimit (0, 9, (int) r.effect)]; most > 0 && ! r.continuation)
                end = juce::jmin (end, (long long) r.start + most);
            return end;
        };

        // Sends one boundary at local tick t, which is song position `pos`
        // (in 16ths) and shows as 16th g on the playhead. resuming: playback
        // starts here (transport start, relocate, loop jump, mode switch).
        static const hv_uint32_t spanHash = hv_stringToHash ("glitch_spansteps");
        static const hv_uint32_t fxHash = hv_stringToHash ("host_fx");
        auto sendBoundary = [&] (long long t, double pos, long long g, double delayMs, bool resuming)
        {
            int idx = (t >= 0 && (songMode || t < loopTicks)) ? glitch::regionIndexAt (regions, regionCount, t) : -1;
            if (idx >= 0 && t >= heardEnd (regions[idx]))
                idx = -1; // cut short: dry from here
            int v = 0;
            double spanEnd = (double) (t + T); // dry runs to the next grid line
            double triggerPos = pos;
            if (idx >= 0)
            {
                const auto& r = regions[idx];
                spanEnd = (double) heardEnd (r);
                if (r.start == t)
                    v = r.continuation ? tieValue : (int) r.effect;
                else if (resuming && ! r.continuation)
                {
                    // Playback that starts inside a region engages it now
                    // rather than staying dry until the next trigger.
                    v = (int) r.effect;
                    triggerPos = pos - (double) (t - r.start) / (double) T;
                }
                else
                {
                    v = tieValue;
                }
            }
            else if (t % T != 0)
            {
                // A region ended between grid lines: dry until the next line.
                spanEnd = (double) ((t / T + 1) * T);
            }

            // Chaos sometimes swaps in a random effect. Rolled here rather than
            // in the patch, so that either version of the effect can play it.
            if (chaosNow > 0.0f && chaosRng.nextFloat() < chaosNow)
            {
                v = chaosRng.nextInt ({ 1, 10 });
                triggerPos = pos;
            }

            // Scheduled at the same offset as its tick so paired values stay
            // coherent even with several boundaries inside one block.
            const double span = juce::jmax (1.0 / (double) T, (spanEnd - (double) t) / (double) T);
            hv_sendMessageToReceiverV (heavy.get(), spanHash, delayMs, "f", span);

            // Snap the shared output stage to the firing effect's stored
            // settings (neutral for dry; ties keep the previous settings).
            const bool g2Plays = usesGlitch2 (v);
            if (v != tieValue)
            {
                sweepSpanStart = triggerPos;
                sweepSpanLength = (pos - triggerPos) + span;
                static const float neutral[5] = { 0.0f, 20000.0f, 0.0f, 1.0f, 1.0f };
                const int effect = (v >= 1 && v <= 9) ? v : 0;
                for (int k = 0; k < 5; ++k)
                {
                    float pv = effect > 0 && ! g2Plays ? postKnob (effect, k) : neutral[k];
                    if (k == 0 && pv > 3.5f)
                        pv = 0.0f; // the Pd strip has no bandstop
                    if (k == 1 && effect > 0 && ! g2Plays)
                    {
                        // freq leaves the gate already at the sweep's start value
                        const int shape = (int) std::lround (sweepRaw[effect - 1][0]->load());
                        if (shape != lfo::sweepOff)
                            pv = juce::jlimit (100.0f, 20000.0f,
                                pv * (float) std::exp2 ((double) outputKnob (effect, lfo::outSweep)
                                                        * lfo::sweepValue (shape, 0.0)));
                    }
                    hv_sendMessageToReceiverV (heavy.get(), postHash[k], delayMs, "f", (double) pv);
                    lastSentPost[k] = pv;
                }
                activePostEffect = effect;

                // A Glitch 2 effect plays in the engine in front of the
                // patch's dry path, so the patch itself stays dry. Offsets
                // are cut to whole samples as Heavy does.
                activeEffect = effect;
                activeIsG2 = g2Plays;
                g2.trigger (g2Plays ? effect : 0, span * 15.0 / bpm * sr, (int) (delayMs * 0.001 * sr));
            }

            // The step value goes first on host_fx; a tick index of 16+ tells
            // the patch to use it instead of its own 16-step table. The index
            // itself is what the playhead reports back (step, or song 16th).
            hv_sendMessageToReceiverV (heavy.get(), fxHash, delayMs, "f", (double) (g2Plays ? 0 : v));
            const long long display = songMode ? juce::jmax (0LL, g) : (long long) stepOf (g);
            sendTick ((int) (16 + display), delayMs);
        };

        // Boundaries go out in song order: one already in the past (after a
        // relocate) never overtakes the swung grid tick sent before it.
        double lastDelayMs = 0.0;
        auto fireGrid = [&] (long long g, double delayMs, bool resuming)
        {
            lastDelayMs = delayMs;
            sendBoundary (localTickOf (g), (double) g, g, delayMs, resuming);
            lastFiredGrid = g;
            lastFiredPos = g * T;
        };

        // Region edges strictly between the grid lines of 16th g, in order.
        auto offGridBoundaries = [&] (long long g, std::array<long long, 8>& out) -> int
        {
            const long long a = localTickOf (g), b = a + T;
            int n = 0;
            auto add = [&] (long long t)
            {
                if (t <= a || t >= b || (! songMode && t >= loopTicks) || n == (int) out.size())
                    return;
                if (n > 0 && out[(size_t) n - 1] == t)
                    return;
                out[(size_t) n++] = t;
            };
            int i = glitch::firstStartingAfter (regions, regionCount, a);
            if (i > 0 && regions[i - 1].end() > a)
                --i; // the region sounding at the grid line may end before the next one
            for (; i < regionCount && regions[i].start < b; ++i)
            {
                add (regions[i].start);
                add (heardEnd (regions[i]));
            }
            return n;
        };

        // Fire the current 16th immediately after any discontinuity, then
        // every boundary inside this block at its exact offset: grid lines,
        // and region edges between them (all pushed late by swing).
        const auto g0 = (long long) std::floor (ppq * 4.0);
        if (g0 != lastFiredGrid)
            fireGrid (g0, swingOf (g0), g0 != lastFiredGrid + 1);

        for (long long g = g0; (double) g / 4.0 < ppqEnd; ++g)
        {
            if (g > g0)
                fireGrid (g, ((double) g / 4.0 - ppq) * 60000.0 / bpm + swingOf (g), false);

            std::array<long long, 8> edges {};
            const int count = offGridBoundaries (g, edges);
            const long long a = localTickOf (g);
            for (int e = 0; e < count; ++e)
            {
                const long long songTick = g * T + (edges[(size_t) e] - a);
                const double pos = (double) songTick / (double) T;
                if (songTick <= lastFiredPos || pos / 4.0 >= ppqEnd)
                    continue;
                const double delayMs = juce::jmax (lastDelayMs, (glitch::swungPosition (pos, swing) - ppq * 4.0) * 15000.0 / bpm);
                lastDelayMs = delayMs;
                sendBoundary (edges[(size_t) e], pos, g, delayMs, false);
                lastFiredPos = songTick;
            }
        }
    }
    else if (wasPlaying)
    {
        sendTick (-1, 0.0); // transport stopped: fall back to dry
        g2.stop();
        activeEffect = 0;
        resetScheduler();
        playheadStep.store (-1, std::memory_order_relaxed);
    }

    wasPlaying = playing;
}

void OpenGlitchAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                             juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;

    if (heavy == nullptr)
        return;

    // MIDI notes 36..51 (C1..D#2) select pattern banks 1..16, Glitch-style live
    // switching. Applied on the message thread via the async updater.
    for (const auto metadata : midiMessages)
    {
        const auto msg = metadata.getMessage();
        if (msg.isNoteOn() && ! isSongMode()) // Song mode has no banks to switch
        {
            const int slot = msg.getNoteNumber() - 36;
            if (slot >= 0 && slot < numPatterns)
            {
                pendingMidiPattern.store (slot);
                triggerAsyncUpdate();
            }
        }
    }

    // Standalone loop player: overwrite the input with the looping file
    // before the engine sees it. Under a real host this whole branch is off.
    if (loopPlayerAvailable())
    {
        {
            const juce::ScopedTryLock adoption (loopLock);
            if (adoption.isLocked() && loopSwapPending)
            {
                std::swap (loopCurrent, loopStaged); // retired buffer dies on the message thread
                loopSwapPending = false;
                loopPosition = 0.0;
            }
        }
        if (loopRestart.exchange (false, std::memory_order_relaxed))
        {
            loopPosition = 0.0;
            standalonePpq = 0.0; // restart the bar with the loop so step 1 lands on its downbeat
            resetScheduler();
        }
        if (loopCurrent != nullptr && loopPlaying.load (std::memory_order_relaxed))
            renderLoopInput (buffer, buffer.getNumSamples());
    }

    updateLfos (buffer.getNumSamples());
    pushChangedParameters();
    pushPostParameters();
    updateG2Settings();
    pushTransport (buffer.getNumSamples());

    const int numSamples = buffer.getNumSamples();

    // Heavy renders in fixed SIMD sub-blocks of up to 8 samples; hv_process
    // requires a multiple of that. Trailing samples of an odd-sized host
    // block are left untouched (dry) — hosts almost always send multiples of 8.
    const int processable = numSamples - (numSamples % 8);
    if (processable == 0)
        return;

    ensureScratch (numSamples);

    const int numIn = getTotalNumInputChannels();
    const int numOut = getTotalNumOutputChannels();

    juce::FloatVectorOperations::copy (scratch[0], buffer.getReadPointer (0), numSamples);
    juce::FloatVectorOperations::copy (scratch[1], buffer.getReadPointer (numIn > 1 ? 1 : 0),
                                       numSamples);

    // Inputs 3 and 4 are the patch's dry path: the plain input, except while
    // a Glitch 2 effect plays.
    g2.process (scratch[0], scratch[1], scratch[4], scratch[5], processable, g2Settings,
                (double) displayBpm.load (std::memory_order_relaxed));

    float* inputs[4]  = { scratch[0], scratch[1], scratch[4], scratch[5] };
    float* outputs[2] = { scratch[2], scratch[3] };

    hv_process (heavy.get(), inputs, outputs, processable);

    if (numOut > 1)
    {
        juce::FloatVectorOperations::copy (buffer.getWritePointer (0), scratch[2], processable);
        juce::FloatVectorOperations::copy (buffer.getWritePointer (1), scratch[3], processable);
    }
    else
    {
        auto* out = buffer.getWritePointer (0);
        juce::FloatVectorOperations::copy (out, scratch[2], processable);
        juce::FloatVectorOperations::add (out, scratch[3], processable);
        juce::FloatVectorOperations::multiply (out, 0.5f, processable);
    }

    // Master output volume (JUCE-side, ramped to avoid zipper noise).
    {
        const float target = modulate (lfo::volume, masterVolumeRaw->load (std::memory_order_relaxed));
        for (int ch = 0; ch < numOut && ch < buffer.getNumChannels(); ++ch)
            buffer.applyGainRamp (ch, 0, processable, lastAppliedVolume, target);
        lastAppliedVolume = target;
    }

    // Diagnostic wet meter: how strongly the engine altered channel 0.
    {
        double diff = 0.0, ref = 0.0;
        const auto* in = scratch[0];
        const auto* out = buffer.getReadPointer (0);
        for (int i = 0; i < processable; ++i)
        {
            const double d = (double) out[i] - in[i];
            diff += d * d;
            ref += (double) in[i] * in[i];
        }
        const float instant = ref > 1e-9 ? (float) std::sqrt (diff / ref) : 0.0f;
        const float smoothed = 0.9f * diagWet.load (std::memory_order_relaxed) + 0.1f * instant;
        diagWet.store (smoothed, std::memory_order_relaxed);
    }

    captureScope (scratch[0], scratch[1], buffer.getReadPointer (0),
                  buffer.getReadPointer (numOut > 1 ? 1 : 0), processable);

    // Amplitude history for the LCD waveform.
    {
        const int idx = outputPeakIndex.load (std::memory_order_relaxed);
        outputPeaks[(size_t) idx & 255] = buffer.getMagnitude (0, 0, processable);
        outputPeakIndex.store (idx + 1, std::memory_order_relaxed);
    }
}

void OpenGlitchAudioProcessor::flushScopeBin()
{
    if (scopeBin < 0)
        return;
    if (scopeTarget == 0)
    {
        scopeIn[(size_t) scopeBin].store (scopeAccIn, std::memory_order_relaxed);
        scopeOut[(size_t) scopeBin].store (scopeAccOut, std::memory_order_relaxed);
    }
    else if (scopeTarget == 1)
    {
        auto quantise = [] (float v) { return (std::uint8_t) std::lround (juce::jmin (1.0f, v) * 255.0f); };
        songScopeIn[(size_t) scopeBin].store (quantise (scopeAccIn), std::memory_order_relaxed);
        songScopeOut[(size_t) scopeBin].store (quantise (scopeAccOut), std::memory_order_relaxed);
    }
}

void OpenGlitchAudioProcessor::captureScope (const float* inL, const float* inR,
                                             const float* outL, const float* outR,
                                             int numSamples)
{
    if (! blockRunning)
    {
        flushScopeBin();
        scopeBin = -1; // stopped: keep the last picture
        return;
    }

    const int target = blockSongMode ? 1 : 0;
    if (target != scopeTarget)
    {
        flushScopeBin();
        scopeTarget = target;
        scopeBin = -1;
    }

    const int length = juce::jlimit (1, maxLoopSteps, (int) std::lround (lengthRaw->load()));
    const double loop = (double) length;
    const int lastBin = blockSongMode ? songScopeBins - 1 : length * scopeBinsPerStep - 1;
    double pos = blockSixteenth;
    if (! blockSongMode)
    {
        pos = std::fmod (pos, loop);
        if (pos < 0.0)
            pos += loop;
    }

    for (int i = 0; i < numSamples; ++i)
    {
        int bin = pos < 0.0 ? -1 : (int) (pos * scopeBinsPerStep);
        if (bin > lastBin)
            bin = blockSongMode ? -1 : lastBin; // past the song end: nothing to record
        if (bin != scopeBin)
        {
            flushScopeBin();
            scopeBin = bin;
            scopeAccIn = scopeAccOut = 0.0f;
        }
        scopeAccIn = juce::jmax (scopeAccIn, std::abs (inL[i]), std::abs (inR[i]));
        scopeAccOut = juce::jmax (scopeAccOut, std::abs (outL[i]), std::abs (outR[i]));
        pos += sixteenthsPerSample;
        if (! blockSongMode && pos >= loop)
            pos -= loop;
    }
    flushScopeBin(); // publish the partial bin so the trace keeps up with the playhead
}

// ---------------------------------------------------------------------------
// Standalone loop player
// ---------------------------------------------------------------------------
juce::String OpenGlitchAudioProcessor::loadLoopFile (const juce::File& file)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr)
        return "can't read " + file.getFileName();

    // A drum break is seconds long; cap absurd drops (10 min) instead of
    // swallowing arbitrary amounts of RAM.
    const auto numSamples = (int) juce::jmin (reader->lengthInSamples,
                                              (juce::int64) (reader->sampleRate * 600.0));
    if (numSamples <= 0)
        return file.getFileName() + " is empty";

    auto sample = std::make_shared<LoopSample>();
    sample->audio.setSize (2, numSamples);
    reader->read (&sample->audio, 0, numSamples, 0, true, true);
    sample->sampleRate = reader->sampleRate > 0.0 ? reader->sampleRate : 44100.0;

    {
        const juce::ScopedLock staging (loopLock);
        loopStaged = std::move (sample);
        loopSwapPending = true;
    }
    loopFileName = file.getFileName();
    loopLoaded.store (true, std::memory_order_relaxed);
    setLoopPlaying (true);
    return {};
}

void OpenGlitchAudioProcessor::setLoopPlaying (bool shouldPlay)
{
    loopPlaying.store (shouldPlay, std::memory_order_relaxed);
    if (shouldPlay)
        loopRestart.store (true, std::memory_order_relaxed);
}

void OpenGlitchAudioProcessor::renderLoopInput (juce::AudioBuffer<float>& buffer, int numSamples)
{
    const auto& src = loopCurrent->audio;
    const int length = src.getNumSamples();
    const double sr = getSampleRate();
    const double ratio = sr > 0.0 ? loopCurrent->sampleRate / sr : 1.0; // linear-interp resample
    const int numChannels = juce::jmin (2, buffer.getNumChannels());

    double pos = loopPosition;
    for (int i = 0; i < numSamples; ++i)
    {
        const int i0 = (int) pos;
        const int i1 = i0 + 1 < length ? i0 + 1 : 0;
        const float frac = (float) (pos - (double) i0);
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float a = src.getSample (ch, i0);
            buffer.setSample (ch, i, a + frac * (src.getSample (ch, i1) - a));
        }
        pos += ratio;
        while (pos >= (double) length)
            pos -= (double) length;
    }
    loopPosition = pos;
}

juce::AudioProcessorEditor* OpenGlitchAudioProcessor::createEditor()
{
    return new OpenGlitchAudioProcessorEditor (*this);
}

bool OpenGlitchAudioProcessor::hasEditor() const              { return true; }

juce::AudioProcessorParameter* OpenGlitchAudioProcessor::getBypassParameter() const
{
    return bypassParam;
}

const juce::String OpenGlitchAudioProcessor::getName() const  { return "GlitchGye"; }
bool OpenGlitchAudioProcessor::acceptsMidi() const            { return true; }
bool OpenGlitchAudioProcessor::producesMidi() const           { return false; }
bool OpenGlitchAudioProcessor::isMidiEffect() const           { return false; }
double OpenGlitchAudioProcessor::getTailLengthSeconds() const { return glitch2::echoSeconds; } // the Delay rings out

int OpenGlitchAudioProcessor::getNumPrograms()                            { return 1; }
int OpenGlitchAudioProcessor::getCurrentProgram()                         { return 0; }
void OpenGlitchAudioProcessor::setCurrentProgram (int)                    {}
const juce::String OpenGlitchAudioProcessor::getProgramName (int)         { return "Default"; }
void OpenGlitchAudioProcessor::changeProgramName (int, const juce::String&) {}

// ---------------------------------------------------------------------------
// Saved state
// ---------------------------------------------------------------------------
juce::ValueTree OpenGlitchAudioProcessor::songToTree() const
{
    const juce::ScopedLock sl (stateLock);
    juce::ValueTree node ("SONG");
    node.setProperty ("format", 2, nullptr);
    node.setProperty ("bars", getSongBars(), nullptr);
    node.setProperty ("regions", glitch::regionsToString (songRegions), nullptr);
    return node;
}

void OpenGlitchAudioProcessor::loadArrangementFrom (juce::ValueTree& state)
{
    // No loaders for older saved forms before release: a session without
    // these nodes simply starts with an empty song and empty banks.
    glitch::RegionList song;
    int bars = 32;
    if (const auto node = state.getChildWithName ("SONG"); node.isValid())
    {
        bars = (int) node.getProperty ("bars", 32);
        song = glitch::regionsFromString (node["regions"].toString(), songTickLimit);
        state.removeChild (node, nullptr);
    }

    std::array<glitch::RegionList, numPatterns> banks;
    std::array<int, numPatterns> lengths;
    lengths.fill (16);
    if (const auto node = state.getChildWithName ("PATTERNS"); node.isValid())
    {
        for (const auto& pattern : node)
        {
            const int index = (int) pattern.getProperty ("index", -1);
            if (index < 0 || index >= numPatterns)
                continue;
            lengths[(size_t) index] = juce::jlimit (1, maxLoopSteps, (int) pattern.getProperty ("length", 16));
            banks[(size_t) index] = glitch::regionsFromString (pattern["regions"].toString(), loopTickLimit);
        }
        state.removeChild (node, nullptr);
    }

    for (auto& bank : banks)
        if ((int) bank.size() > LoopSnapshot::capacity)
            bank.resize ((size_t) LoopSnapshot::capacity);
    if ((int) song.size() > SongSnapshot::capacity)
        song.resize ((size_t) SongSnapshot::capacity);
    for (auto& r : song)
        r.continuation = false;

    const auto slotParam = state.getChildWithProperty ("id", "pattern_select");
    const juce::ScopedLock sl (stateLock);
    songRegions = std::move (song);
    patternRegions = std::move (banks);
    patternLengths = lengths;
    activeSlot = juce::jlimit (0, numPatterns - 1, (int) std::lround ((float) slotParam.getProperty ("value", 0.0f)));
    setSongBars (bars);
    publishSong();
    publishLoop();
    regionsVersion.fetch_add (1, std::memory_order_relaxed);
}

void OpenGlitchAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    // Hosts may call this from any thread, mid-edit: hold the lock every
    // change to the arrangement takes, so the snapshot is never half-changed.
    std::unique_ptr<juce::XmlElement> xml;
    {
        const juce::ScopedLock sl (stateLock);
        auto state = apvts.copyState();
        state.appendChild (songToTree(), nullptr);
        state.appendChild (patternsToTree(), nullptr);
        state.setProperty ("tl_zoom", getTimelineZoom(), nullptr);
        state.setProperty ("tl_follow", getTimelineFollow(), nullptr);
        state.setProperty ("tl_scroll", getTimelineScroll(), nullptr);
        state.setProperty ("tl_snap", (int) getTimelineSnap(), nullptr);
        state.setProperty ("meter", getManualMeter().toString(), nullptr);
        state.setProperty ("editor_scale", getEditorScale(), nullptr);
        xml = state.createXml();
    }
    if (xml != nullptr)
        copyXmlToBinary (*xml, destData);
}

void OpenGlitchAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        if (xml->hasTagName (apvts.state.getType()))
        {
            const juce::ScopedLock sl (stateLock);
            auto state = juce::ValueTree::fromXml (*xml);

            // The plugin keeps the arrangement and view settings itself: take
            // them out of the tree before handing the rest to the parameters.
            loadArrangementFrom (state);
            // A different arrangement (the host's undo, or a project load):
            // the plugin's own history no longer applies to it.
            undoSteps.clear();
            redoSteps.clear();
            gestureDepth = 0;
            gestureBefore = {};
            setTimelineZoom ((int) state.getProperty ("tl_zoom", 1));
            setTimelineFollow ((bool) state.getProperty ("tl_follow", true));
            setTimelineScroll ((int) state.getProperty ("tl_scroll", 0));
            setTimelineSnap ((glitch::Snap) (int) state.getProperty ("tl_snap", 0));
            setEditorScale ((double) state.getProperty ("editor_scale", 1.0));
            setManualMeter (glitch::meterFromString (state.getProperty ("meter", "4/4").toString(), {}));
            for (auto* id : { "tl_zoom", "tl_follow", "tl_scroll", "tl_snap", "editor_scale", "meter" })
                state.removeProperty (id, nullptr);

            apvts.replaceState (state);
            activeSlot = patternParam->getIndex();
            patternLengths[(size_t) activeSlot] = juce::jlimit (1, maxLoopSteps, (int) std::lround (lengthRaw->load()));
            publishLoop();
        }
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new OpenGlitchAudioProcessor();
}
