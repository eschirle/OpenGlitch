#pragma once

#include <algorithm>
#include <cmath>

// Pure LFO / modulation math, kept free of JUCE so it can be unit-tested
// standalone. Phases are in [0,1); outputs are bipolar [-1,1].
namespace lfo
{
enum Shape { sine = 0, triangle, saw, square, random };

// Modulation destinations, in the order of the target menu: the master section,
// then each effect's own knobs followed by its five output knobs. The choice
// index equals the enum value, and OpenGlitchAudioProcessor::lfoTargets() has
// the names. lfo1Rate/lfo1Depth are only reachable from LFO 2 (that's the
// derivative, LFO-into-LFO behaviour) and must stay last so "every target
// below lfo1Rate is a parameter target" holds.
enum Output { outFreq = 0, outPan, outMix, outGain, outSweep, numOutputs };
enum Target
{
    off = 0,
    chaos, drive, driveMix, resonance, filterFreq, filterMix, masterSweep, stepEnv, masterMix, volume,
    tapeDown, tapeUp, tapeOut,
    modFreq = tapeOut + numOutputs, modDepth, modFm, modOsc, modSpread, modAttack, modRelease, modOut,
    retrigInitial = modOut + numOutputs, retrigFinal, retrigGlide, retrigDecay, retrigPitch, retrigOut,
    shuffleSize = retrigOut + numOutputs, shuffleRange, shuffleReverse, shuffleOut,
    reverseLength = shuffleOut + numOutputs, reverseOut,
    crushFreq = reverseOut + numOutputs, crushBits, crushFm, crushAttack, crushRelease, crushOut,
    gateStep = crushOut + numOutputs, gateSmooth, gateDuty, gateOut,
    delayTime = gateOut + numOutputs, delayFeedback, delayOut,
    stretchSpeed = delayOut + numOutputs, stretchOut,
    lfo1Rate = stretchOut + numOutputs, lfo1Depth, numTargets
};
constexpr int outputsOf[9] = { tapeOut, modOut, retrigOut, shuffleOut, reverseOut, crushOut, gateOut, delayOut, stretchOut };

// 16th-note steps per LFO cycle, indexed by the rate choice parameter
// (1/16 ... 1/2, then 1, 2 and 4 bars of the session's meter).
inline double stepsPerCycle (int rateIndex, double sixteenthsPerBar = 16.0)
{
    static const double notes[] = { 1.0, 2.0, 4.0, 8.0 };
    static const double bars[] = { 1.0, 2.0, 4.0 };
    const int i = std::clamp (rateIndex, 0, 6);
    return i < 4 ? notes[i] : bars[i - 4] * sixteenthsPerBar;
}

// heldRandom is the sample-and-hold value refreshed by the caller on wrap.
inline double shapeValue (int shape, double phase, double heldRandom)
{
    switch (shape)
    {
        case sine:     return std::sin (phase * 2.0 * 3.141592653589793);
        case triangle: return phase < 0.5 ? 4.0 * phase - 1.0 : 3.0 - 4.0 * phase;
        case saw:      return 2.0 * phase - 1.0;
        case square:   return phase < 0.5 ? 1.0 : -1.0;
        case random:   return heldRandom;
        default:       return 0.0;
    }
}

// Targets with a range of their own, in applyMod. The rest move by up to half
// of the knob's travel either way, and note lengths by lengthFactor.
inline bool hasOwnRange (int target)
{
    switch (target)
    {
        case filterFreq: case drive: case chaos: case modFreq: case retrigPitch: case gateDuty:
        case crushFreq: case crushBits: case delayFeedback: case stretchSpeed: return true;
        default: return false;
    }
}

// Combine a bipolar contribution c (already depth-scaled) with a parameter's
// base value. Frequency-ish targets are exponential (octaves), the rest are
// linear offsets, all clamped to the parameter's range.
inline float applyMod (int target, float base, double c)
{
    switch (target)
    {
        case filterFreq:    return std::clamp (base * (float) std::exp2 (3.0 * c), 100.0f, 20000.0f);
        case drive:         return std::clamp (base + 4.0f * (float) c, 1.0f, 10.0f);
        case chaos:         return std::clamp (base + (float) c, 0.0f, 1.0f);
        case modFreq:       return std::clamp (base * (float) std::exp2 (3.0 * c), 1.0f, 5000.0f);
        case retrigPitch:   return std::clamp (base * (float) std::exp2 (c), 0.25f, 2.0f);
        case gateDuty:      return std::clamp (base + 0.45f * (float) c, 0.05f, 0.95f);
        case crushFreq:     return std::clamp (base * (float) std::exp2 (3.0 * c), 1.0f, 22050.0f);
        case crushBits:     return std::clamp (base + 7.5f * (float) c, 1.0f, 16.0f);
        case delayFeedback: return std::clamp (base + 0.5f * (float) c, 0.0f, 0.95f);
        case stretchSpeed:  return std::clamp (base + 0.45f * (float) c, 0.1f, 1.0f);
        default:            return base;
    }
}

// Note lengths move without steps, between half and double. Up is shorter,
// the way their knobs turn.
inline double lengthFactor (double c) { return std::exp2 (-std::clamp (c, -1.0, 1.0)); }

// Per-step filter sweep envelopes (the original's waveform-button row):
// unipolar 0..1 over the step/span phase, scaled into octaves by the caller.
enum SweepShape { sweepOff = 0, sweepDown, sweepUp, sweepTri, sweepSine, sweepSquare };

inline double sweepValue (int shape, double phase)
{
    const double p = std::clamp (phase, 0.0, 1.0);
    switch (shape)
    {
        case sweepDown:   return 1.0 - p;
        case sweepUp:     return p;
        case sweepTri:    return 1.0 - std::abs (2.0 * p - 1.0);
        case sweepSine:   return 0.5 - 0.5 * std::cos (p * 2.0 * 3.141592653589793);
        case sweepSquare: return p < 0.5 ? 1.0 : 0.0;
        default:          return 0.0;
    }
}

struct State
{
    double phase = 0.0;
    double previousPhase = 1.0; // forces a fresh random value on the first cycle
    double heldRandom = 0.0;
};

// Advances (or ppq-locks) one LFO and returns its bipolar, depth-scaled value.
// nextRandom supplies a new [-1,1] value whenever the phase wraps.
template <typename NextRandom>
inline double advance (State& s, int shape, double cycleHz, double depth,
                       double blockSeconds, bool lockToPpq, double ppqPhase,
                       NextRandom&& nextRandom)
{
    if (lockToPpq)
        s.phase = ppqPhase - std::floor (ppqPhase);
    else
        s.phase += blockSeconds * cycleHz;

    if (s.phase >= 1.0)
        s.phase -= std::floor (s.phase);

    if (s.phase < s.previousPhase)
        s.heldRandom = nextRandom();
    s.previousPhase = s.phase;

    return shapeValue (shape, s.phase, s.heldRandom) * depth;
}
} // namespace lfo
