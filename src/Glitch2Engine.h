#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

// The nine effects. They started as an independent implementation of how
// Glitch 2's effects behave, and took in the best of OpenGlitch's own.
// Free of JUCE so it can be tested on its own.
//
// The engine sits in front of the Pd patch's dry path. While no
// effect is playing it passes the input through untouched; a trigger fades
// from there into the effect over 1 ms, and back again at the end. Like the
// original, every effect starts from a clean state at its trigger: it only
// knows the audio since the region began. The Delay's echoes are the one thing
// that outlasts its region (see Echoes). The Retrigger, Shuffler and Reverser, which differ
// from the original, also use what played before the region.
namespace glitch2
{
constexpr double pi = 3.14159265358979323846;
constexpr double tapeSeconds = 15.0; // recording length: the longest TapeStop / Stretcher region
constexpr double retrigLookback = 4.6; // seconds: the longest repeat, 1/4D, at 20 BPM
constexpr double echoSeconds = 60.0 / 32.0 * 1.5; // the longest echo, 1/4D at 32 BPM
constexpr double historySeconds = 30.1; // twice the longest Reverser region

// --- note lengths -----------------------------------------------------------
// Time settings are picked from lists. beats is in quarter notes; negative
// means a fraction of the region (-1 = all of it, -0.5 = half).
struct Note
{
    std::string name;
    double beats;
};
using NoteList = std::vector<Note>;

// Straight, triplet and dotted lengths from 1/longest to 1/shortest, longest
// first. The two ends have only the variants that stay inside the range.
inline NoteList notesBetween (double longestBeats, double shortestBeats)
{
    NoteList notes;
    for (int p = -1; p <= 8; ++p)
    {
        const double beats = 4.0 / std::exp2 (p);
        const std::string base = p < 0 ? std::string ("2/1") : "1/" + std::to_string (1 << p);
        for (const auto& n : { Note { base + "D", beats * 1.5 }, Note { base, beats }, Note { base + "T", beats / 1.5 } })
            if (n.beats <= longestBeats + 1e-9 && n.beats >= shortestBeats - 1e-9)
                notes.push_back (n);
    }
    std::stable_sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b) { return a.beats > b.beats; });
    return notes;
}

inline NoteList withRegion (NoteList notes, bool half)
{
    if (half)
        notes.insert (notes.begin(), { "1/2 region", -0.5 });
    notes.insert (notes.begin(), { "Region", -1.0 });
    return notes;
}

inline const NoteList& tapeNotes()     { static const auto n = withRegion (notesBetween (8.0, 4.0 / 64.0), false); return n; }
inline const NoteList& retrigNotes()   { static const auto n = notesBetween (1.5, 4.0 / 256.0 / 1.5); return n; }
inline const NoteList& reverseNotes()  { static const auto n = withRegion (notesBetween (4.0, 4.0 / 256.0), true); return n; }
inline const NoteList& stepNotes()     { static const auto n = notesBetween (1.5, 4.0 / 256.0 / 1.5); return n; }
inline const NoteList& gateNotes()     { static const auto n = notesBetween (4.0, 4.0 / 128.0 / 1.5); return n; }

inline int indexOf (const NoteList& notes, const std::string& name)
{
    for (size_t i = 0; i < notes.size(); ++i)
        if (notes[i].name == name)
            return (int) i;
    return 0;
}

// The length at a position in a list, which may fall between two notes: the
// lengths in between are filled in evenly by ratio. Shares of the region have
// nothing in between, so there the nearest entry counts.
inline double beatsAt (const NoteList& notes, double position)
{
    const int last = (int) notes.size() - 1;
    const int nearest = std::clamp ((int) std::lround (position), 0, last);
    if (std::abs (position - nearest) < 1.0e-3 || notes[(size_t) nearest].beats < 0.0)
        return notes[(size_t) nearest].beats;
    const int i = std::clamp ((int) std::floor (position), 0, last - 1);
    const double a = notes[(size_t) i].beats, b = notes[(size_t) i + 1].beats;
    if (a < 0.0) // just short of the longest note
        return b;
    return a * std::pow (b / a, std::clamp (position - i, 0.0, 1.0));
}

// The other way round, for a length in beats; the ends of the list are the limits.
inline double positionOf (const NoteList& notes, double beats)
{
    size_t i = 0;
    while (notes[i].beats < 0.0)
        ++i;
    if (beats >= notes[i].beats)
        return (double) i;
    for (; i + 1 < notes.size(); ++i)
        if (beats >= notes[i + 1].beats)
            return (double) i + std::log (notes[i].beats / beats) / std::log (notes[i].beats / notes[i + 1].beats);
    return (double) notes.size() - 1.0;
}

// --- settings ---------------------------------------------------------------

struct Settings
{
    double smooth = 1.0; // ms: the fade from one region to the next

    // 1 TapeStop
    double tapeDown = -1.0, tapeUp = 4.0;             // beats (see Note)
    int tapeMode = 1;                                 // stop/start, stop, start/stop, start
    // 2 Modulator
    double modFreq = 440.0, modDepth = 1.0, modOsc = 0.0, modFm = 0.0; // modFm in Hz
    double modAttack = 2.5, modRelease = 25.0, modSpread = 0.0;
    // 3 Retrigger
    double retrigStart = 0.0625, retrigEnd = 0.25, retrigDecay = 0.0; // decay: the level lost by the end of the region
    double retrigGlide = 1.0;                         // how long it takes to reach retrigEnd, in regions
    double retrigPitch = 1.0;                         // playback speed, 0.25 to 2
    // 4 Shuffler
    double shufSize = 0.25, shufRange = 2.0, shufReverse = 0.0; // slice length and reach in beats, chance
    // 5 Reverser
    double revLength = -1.0; // beats (see Note)
    bool revBounce = false;
    // 6 Crusher (Lofi)
    double lofiFreq = 11025.0, lofiBits = 8.0, lofiFm = 0.0, lofiAttack = 2.5, lofiRelease = 25.0;
    bool lofiUnsigned = false;
    // 7 Gater
    double gateStep = 0.25, gateSmooth = 0.05, gateDuty = 0.5; // step: open, then closed
    // 8 Delay
    double delayTime = 0.25, delayFeedback = 0.5; // feedback also sets the first echo's level
    // 9 Stretcher
    double strSpeed = 0.25, strGrain = 25.0, strSmooth = 0.5, strGm = 0.0; // grain, gm in ms
    double strAttack = 2.5, strRelease = 25.0;
    bool strKeepPitch = true;

    // Per-effect output strip, index 1..9.
    struct Strip
    {
        int filter = 0; // off, lowpass, highpass, bandpass, bandstop
        double freq = 1840.0, pan = 0.0, mix = 1.0, gain = 1.0;
    };
    std::array<Strip, 10> strip {};
};

// --- building blocks --------------------------------------------------------
// The fade shape used nearly everywhere: a raised sine through a quarter sine.
class SCurve
{
public:
    SCurve()
    {
        for (int i = 0; i <= size; ++i)
            table[(size_t) i] = (float) std::sin (pi / 4.0 * (1.0 + std::sin (pi * ((double) i / size - 0.5))));
        table[(size_t) size + 1] = table[(size_t) size];
    }
    double operator() (double t) const noexcept
    {
        t = std::clamp (t, 0.0, 1.0) * size;
        const int i = (int) t;
        const double a = table[(size_t) i];
        return a + (t - i) * ((double) table[(size_t) i + 1] - a);
    }

private:
    static constexpr int size = 2048;
    std::array<float, size + 2> table {};
};

struct Random // xorshift: small, seedable, audio-thread safe
{
    std::uint32_t state = 0x9e3779b9u;
    void seed (std::uint32_t s) noexcept { state = s * 2654435761u ^ 0x9e3779b9u; if (state == 0) state = 1; }
    double next() noexcept
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return (double) state / 4294967296.0;
    }
};

// Knob smoothing: a one-pole that covers 1/64 of the distance per sample.
struct Smoother
{
    double value = 0.0;
    double step (double target, double coeff) noexcept { return value += (target - value) * coeff; }
};

// Peak follower, then a second pole ten times slower than the attack.
struct Follower
{
    double peak = 0.0, out = 0.0, a = 0.0, r = 0.0, b = 0.0;
    void set (double sr, double attackMs, double releaseMs) noexcept
    {
        a = std::exp (-1000.0 / (sr * attackMs));
        r = std::exp (-1000.0 / (sr * releaseMs));
        b = std::exp (-100.0 / (sr * attackMs));
    }
    double step (double level) noexcept
    {
        const double c = level >= peak ? a : r;
        peak = level + c * (peak - level);
        out = peak + b * (out - peak);
        return out;
    }
};

// Four one-pole stages with resonance feedback and a soft-clipped last stage
// (the widely published "Moog VCF" structure).
struct Ladder
{
    double x1 = 0, y1 = 0, y2 = 0, y3 = 0, y4 = 0;
    double step (double in, int mode, double p, double k, double res) noexcept
    {
        constexpr double scale = 524288.0 / 32767.0;
        const double x = in / scale - res * y4;
        const double a = (x + x1) * p - k * y1;
        const double b = (a + y1) * p - k * y2;
        const double c = (b + y2) * p - k * y3;
        double d = (c + y3) * p - k * y4;
        d = std::clamp (d - d * d * d / 6.0, -6.25, 6.25);
        x1 = x; y1 = a; y2 = b; y3 = c; y4 = d;
        switch (mode)
        {
            case 1: return scale * d * (1.0 + res);
            case 2: return scale * (x - d - (b - c));
            case 3: return scale * 3.1 * (c - d);
            case 4: return in - scale * 3.1 * (c - d);
            default: return in;
        }
    }
};

inline double catmullRom (double a, double b, double c, double d, double f) noexcept
{
    return b + f * (0.5 * (c - a) + f * (a - 2.5 * b + 2.0 * c - 0.5 * d + f * (1.5 * (b - c) + 0.5 * (d - a))));
}

struct Frame
{
    double l = 0.0, r = 0.0;
};

// The input so far, whatever is playing.
struct History
{
    std::array<std::vector<float>, 2> ring;
    size_t end = 0;      // where the next sample goes
    long long heard = 0; // samples since playback started

    void prepare (int size)
    {
        for (auto& r : ring)
            r.assign ((size_t) size, 0.0f);
        end = 0;
        heard = 0;
    }
    void push (float l, float r) noexcept
    {
        ring[0][end] = l;
        ring[1][end] = r;
        if (++end == ring[0].size())
            end = 0;
        ++heard;
    }
    // The input `ago` samples before the latest one, or the oldest there is.
    Frame back (int ago) const noexcept
    {
        const size_t size = ring[0].size();
        const auto oldest = (int) std::clamp (heard - 1, 0LL, (long long) size - 1);
        const size_t at = (end + size - 1 - (size_t) std::clamp (ago, 0, oldest)) % size;
        return { (double) ring[0][at], (double) ring[1][at] };
    }
};

// Filter, pan, mix and gain at the end of an effect.
class OutputStrip
{
public:
    void start (const Settings::Strip& st, double sampleRate) noexcept
    {
        sr = sampleRate;
        smoothing = std::min (1.0, 44100.0 / sr / 64.0);
        clock = 0;
        ladder = {};
        freq.value = st.freq;
        const auto pan = panGains (st);
        gainL.value = pan.l;
        gainR.value = pan.r;
        mix.value = st.mix;
    }

    Frame process (Frame wet, Frame dry, const Settings::Strip& st) noexcept
    {
        freq.step (st.freq, smoothing);
        if ((clock++ & 15) == 0 && st.filter > 0)
        {
            const double w = std::min (freq.value, sr * 0.49875) * 1.84 / sr;
            pole = w + 0.8 * w * (1.0 - w);
            res = filterQ * std::exp (1.258 * (1.0 - w) * (1.0 - w));
        }
        if (st.filter > 0)
        {
            wet.l = ladder[0].step (wet.l, st.filter, pole, 2.0 * pole - 1.0, res);
            wet.r = ladder[1].step (wet.r, st.filter, pole, 2.0 * pole - 1.0, res);
        }
        const auto pan = panGains (st);
        const double m = mix.step (st.mix, smoothing);
        return { (dry.l + (wet.l - dry.l) * m) * gainL.step (pan.l, smoothing),
                 (dry.r + (wet.r - dry.r) * m) * gainR.step (pan.r, smoothing) };
    }

private:
    static Frame panGains (const Settings::Strip& st) noexcept
    {
        const double p = std::clamp (0.5 * (st.pan + 1.0), 0.0, 1.0);
        const double root2 = 1.4142135623730951;
        return { std::sqrt (1.0 - p) * root2 * st.gain, std::sqrt (p) * root2 * st.gain };
    }

    static constexpr double filterQ = 0.2; // Glitch 2's default; not adjustable here
    double sr = 44100.0, smoothing = 1.0 / 64.0, pole = 0.5, res = 0.0;
    long long clock = 0;
    std::array<Ladder, 2> ladder {};
    Smoother freq, gainL, gainR, mix;
};

// --- one playing effect -----------------------------------------------------
class Voice
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        capacity = (int) (sr * tapeSeconds) + 8;
        for (auto& b : buffer)
            b.assign ((size_t) capacity, 0.0f);
        for (auto& b : before)
            b.assign ((size_t) (sr * retrigLookback), 0.0f);
        smoothing = std::min (1.0, 44100.0 / sr / 64.0);
    }

    // Starts an effect from a clean state. spanSamples: the region's length.
    void start (int newEffect, double spanSamples, const Settings& s, double beatSamples) noexcept
    {
        effect = newEffect;
        span = std::max (1.0, spanSamples);
        beat = beatSamples;
        written = 0;
        clock = 0;
        follower = {};
        strip.start (s.strip[(size_t) effect], sr);

        phase = pi / 2.0;
        tapePos = 0.0;
        tapePhase = 0.0;
        tapeUp = s.tapeMode >= 2;
        loopPos = loopTail = loopFade = loopLength = 0;
        loopRate = tailRate = 1.0;
        loopStart = tailStart = 0.0;
        numBefore = 0;
        glide = 0.0;
        level = 1.0;
        turnAt = 0;
        holdPhase = 0.0;
        held = {};
        gatePhase = 0.0;
        gateOpen = true;
        gatePos = gateFade = 0;
        grain = {};
        pitchKept = s.strKeepPitch ? 1.0 : 0.0;
        stretchPos = 0.0;
        sliceLeft = 0.0;
        head = tail = 0;
        headDir = tailDir = 1;
        sliceFade = sliceFadeLength = 0;
        k1.value = effect == 2 ? s.modFreq : effect == 6 ? s.lofiFreq : s.strSpeed;
        k2.value = s.modDepth;
        k3.value = s.modOsc;
        k4.value = s.modSpread;
        configure (s, beatSamples);
    }

    // Hands over the input from just before the trigger, out of a ring whose
    // next write position is `end`. The Retrigger needs it to pitch up.
    void remember (const std::array<std::vector<float>, 2>& ring, size_t end) noexcept
    {
        const size_t size = ring[0].size();
        numBefore = (int) std::min ({ size, before[0].size(), (size_t) (1.5 * beat + sr * 0.001) + 16 });
        const size_t count = (size_t) numBefore, start = (end + size - count) % size, first = std::min (count, size - start);
        for (size_t ch = 0; ch < 2; ++ch)
        {
            std::copy_n (ring[ch].begin() + (std::ptrdiff_t) start, first, before[ch].begin());
            std::copy_n (ring[ch].begin(), count - first, before[ch].begin() + (std::ptrdiff_t) first);
        }
    }

    // Per block: everything that doesn't need a new value every sample.
    void configure (const Settings& s, double beatSamples) noexcept
    {
        beat = beatSamples;
        if (effect == 2)
            follower.set (sr, s.modAttack, s.modRelease);
        else if (effect == 6)
            follower.set (sr, s.lofiAttack, s.lofiRelease);
        else if (effect == 9)
            follower.set (sr, s.strAttack, s.strRelease);
    }

    Frame process (Frame in, const History& history, const Settings& s, const SCurve& curve, Random& rng) noexcept
    {
        Frame wet = in;
        switch (effect)
        {
            case 1: wet = tapeStop (in, s, curve); break;
            case 2: wet = modulator (in, s); break;
            case 3: wet = retrigger (in, s, curve); break;
            case 4: wet = shuffler (history, s, curve, rng); break;
            case 5: wet = reverser (history, s, curve); break;
            case 6: wet = lofi (in, s); break;
            case 7: wet = gater (in, s, curve); break;
            case 8: break; // the input plays on, and Echoes adds the rest
            case 9: wet = stretcher (in, s, curve); break;
            default: return in;
        }
        const auto out = strip.process (wet, in, s.strip[(size_t) effect]);
        ++clock;
        return out;
    }

private:
    static constexpr double hair = 1.0e-9; // absorbs rounding in the running phases
    double samplesFor (double beats) const noexcept { return std::max (1.0, beats < 0.0 ? -beats * span : beats * beat); }

    void record (Frame in) noexcept
    {
        if (written < capacity)
        {
            buffer[0][(size_t) written] = (float) in.l;
            buffer[1][(size_t) written] = (float) in.r;
            ++written;
        }
    }
    double read (int ch, int i) const noexcept
    {
        return i >= 0 && i < written ? (double) buffer[(size_t) ch][(size_t) i] : 0.0;
    }
    Frame read (int i) const noexcept { return { read (0, i), read (1, i) }; }
    static Frame blend (Frame a, Frame b, double g) noexcept // a at 0, b at 1
    {
        return { a.l + (b.l - a.l) * g, a.r + (b.r - a.r) * g };
    }

    // The tape is recorded from the trigger and read by a second playhead
    // whose speed follows the S-curve: 1 to 0 and/or 0 to 1.
    Frame tapeStop (Frame in, const Settings& s, const SCurve& curve) noexcept
    {
        record (in);
        const double length = samplesFor (tapeUp ? s.tapeUp : s.tapeDown);
        const double ramp = curve (tapePhase);
        const double rate = tapeUp ? ramp : 1.0 - ramp;
        const double gain = rate < 0.01 ? curve (rate * 100.0) : 1.0; // no stuck DC while stopped

        const int i = std::min ((int) tapePos, written - 1);
        const double f = tapePos - std::floor (tapePos);
        double out[2];
        for (int ch = 0; ch < 2; ++ch)
            out[ch] = gain * catmullRom (read (ch, std::max (0, i - 3)), read (ch, std::max (0, i - 2)),
                                         read (ch, std::max (0, i - 1)), read (ch, i), f);
        tapePos = std::min (tapePos + rate, (double) (capacity - 1));
        if (tapePhase + hair < 1.0)
            tapePhase += 1.0 / length; // running, so a new length doesn't jump
        else if (s.tapeMode == 0 || s.tapeMode == 2) // stop/start and start/stop keep cycling
        {
            tapeUp = ! tapeUp;
            tapePhase = 0.0;
        }
        return { out[0], out[1] };
    }

    Frame modulator (Frame in, const Settings& s) noexcept
    {
        const double env = follower.step ((std::abs (in.l) + std::abs (in.r)) * 0.5);
        const double f = std::clamp (k1.step (s.modFreq, smoothing) + env * s.modFm, std::min (1.0, s.modFreq), 5000.0);
        const double depth = k2.step (s.modDepth, smoothing), osc = k3.step (s.modOsc, smoothing);
        const double half = k4.step (s.modSpread, smoothing) * pi / 2.0;
        const double a = std::sin (phase - half), b = std::sin (phase + half);
        phase = std::fmod (phase + 2.0 * pi * f / sr, 2.0 * pi);
        return { in.l * (1.0 - depth + depth * a) + a * osc, in.r * (1.0 - depth + depth * b) + b * osc };
    }

    // Repeats the start of the recording. The repeat length glides in length
    // (not rate) and is taken afresh at each repeat; each restart crossfades
    // for 1 ms with where the last repeat was heading. Pitched up, a repeat
    // needs more audio than has gone by, so it starts before the trigger and
    // catches up with the input as it ends.
    Frame readLoop (int n, double start, double rate) const noexcept
    {
        if (rate > 0.999999 && rate < 1.000001)
            return read (n);
        const double pos = start + n * rate;
        const int i = (int) std::floor (pos);
        auto tap = [this] (int ch, int k)
        {
            return k >= 0 ? read (ch, k) : k >= -numBefore ? (double) before[(size_t) ch][(size_t) (numBefore + k)] : 0.0;
        };
        const double f = pos - i;
        return { catmullRom (tap (0, i - 1), tap (0, i), tap (0, i + 1), tap (0, i + 2), f),
                 catmullRom (tap (1, i - 1), tap (1, i), tap (1, i + 1), tap (1, i + 2), f) };
    }
    Frame retrigger (Frame in, const Settings& s, const SCurve& curve) noexcept
    {
        record (in);
        const int fade = std::max (1, (int) (sr * 0.001));
        if (loopPos == 0)
        {
            const double most = capacity - fade - 2.0;
            loopLength = (int) std::lround (std::min (most, samplesFor (s.retrigStart) * (1.0 - glide)
                                                                + samplesFor (s.retrigEnd) * glide));
            tailStart = loopStart;
            tailRate = loopRate;
            loopRate = std::clamp (s.retrigPitch, 0.25, 2.0);
            loopStart = -3.0 - std::max (0.0, loopRate - 1.0) * (loopLength + fade); // 3: room to interpolate
            if (clock == 0)
            {
                tailStart = loopStart;
                tailRate = loopRate;
            }
            loopFade = 0;
        }
        Frame out = readLoop (loopPos, loopStart, loopRate);
        if (loopFade < fade)
        {
            out = blend (readLoop (loopTail, tailStart, tailRate), out, curve ((double) loopFade / fade));
            ++loopTail;
            ++loopFade;
        }
        out.l *= level;
        out.r *= level;
        if (loopPos < loopLength)
            ++loopPos;
        else
        {
            loopTail = loopPos;
            loopPos = 0;
        }
        glide = std::min (1.0, glide + 1.0 / std::max (1.0, s.retrigGlide * span));
        level = std::max (0.0, level - s.retrigDecay / span); // one fade, not one per repeat
        return out;
    }

    // Starts the next slice: one of those within reach, the live one included,
    // all equally likely. Positions count samples from the trigger, so audio
    // from before the region is negative.
    struct Jump { int to, direction; };
    Jump pickSlice (const History& history, const Settings& s, Random& rng) noexcept
    {
        const double length = std::max (sr * 0.002, s.shufSize * beat);
        const double known = (double) (history.heard - 1);
        int choices = (int) (std::min (s.shufRange * beat, known) / length + 1e-6);
        if (choices == 0 && known >= length)
            choices = 1; // a slice longer than RANGE
        // Played backwards, the oldest slice runs one more length into the past.
        choices = std::clamp (choices, 0, (int) (((double) history.ring[0].size() - sr * 0.004) / length) - 1);
        // The live slice can't play backwards, as it hasn't happened yet.
        const bool backwards = rng.next() < s.shufReverse && choices > 0;
        const double pick = rng.next();
        const int ago = backwards ? 1 + std::min (choices - 1, (int) (pick * choices))
                                  : std::min (choices, (int) (pick * (choices + 1)));
        sliceLeft += length;
        return { written - (int) std::lround (backwards ? length * (ago - 1) + 1.0 : length * ago), backwards ? -1 : 1 };
    }
    // Moves the playhead, crossfading from where it was. at (i) reads the input
    // at position i.
    template <typename Read>
    void jump (Jump j, Read&& at) noexcept
    {
        if (sliceFade > 0) // very short slices: the last jump ends here
        {
            head = tail;
            headDir = tailDir;
        }
        tail = j.to;
        tailDir = j.direction;
        // Bigger jumps in the waveform get longer crossfades, 0.25 to 2 ms.
        const double size = std::abs (at (head).l - at (tail).l) * 0.25;
        const double shape = (std::pow (16.0, std::pow (size, 0.1)) - 1.0) / 15.0;
        sliceFadeLength = sliceFade = std::max (1, (int) std::lround (sr * (0.00025 + 0.00175 * (size > 0.0 ? shape : 0.0))));
    }
    template <typename Read>
    Frame playhead (Read&& at, const SCurve& curve) noexcept
    {
        Frame out = at (head);
        if (sliceFade > 0)
        {
            out = blend (out, at (tail), curve ((double) (sliceFadeLength - sliceFade) / sliceFadeLength));
            tail += tailDir;
            head += headDir;
            if (--sliceFade == 0)
            {
                head = tail;
                headDir = tailDir;
            }
        }
        else
            head += headDir;
        ++written;
        return out;
    }

    // At each boundary, jump to another slice.
    Frame shuffler (const History& history, const Settings& s, const SCurve& curve, Random& rng) noexcept
    {
        auto at = [&] (int i) { return history.back (written - i); };
        if (sliceLeft <= 0.0)
            jump (pickSlice (history, s, rng), at);
        sliceLeft -= 1.0;
        return playhead (at, curve);
    }

    // Plays what came just before, backwards. Every LENGTH it starts again
    // from the present. With BOUNCE it goes back for half of LENGTH, returns
    // forwards for the other half, and keeps to the audio before the region.
    Frame reverser (const History& history, const Settings& s, const SCurve& curve) noexcept
    {
        // Before playback started there was silence.
        const auto known = (double) std::min (history.heard - 1, (long long) history.ring[0].size() - 1);
        auto at = [&] (int i)
        {
            const Frame f = history.back (written - i);
            const double g = std::clamp ((known - (written - i)) / (sr * 0.002), 0.0, 1.0);
            return Frame { f.l * g, f.r * g };
        };
        if (sliceLeft <= 0.0)
        {
            const double length = std::max (sr * 0.002, samplesFor (s.revLength));
            sliceLeft += length;
            turnAt = s.revBounce ? std::max (1, (int) std::lround (length * 0.5)) : 0;
            if (written == 0 || (s.revBounce && sliceFade == 0 && headDir > 0)) // nothing to skip over
            {
                head = -1;
                headDir = -1;
            }
            else
                jump ({ s.revBounce ? -1 : written - 1, -1 }, at);
        }
        else if (turnAt > 0 && --turnAt == 0)
            (sliceFade > 0 ? tailDir : headDir) = 1;
        sliceLeft -= 1.0;
        return playhead (at, curve);
    }

    Frame lofi (Frame in, const Settings& s) noexcept
    {
        const double env = follower.step ((std::abs (in.l) + std::abs (in.r)) * 0.5);
        const double f = std::clamp (k1.step (s.lofiFreq, smoothing) + env * s.lofiFm, 1.0, 22050.0);
        const double step = std::min (1.0, f / sr);
        if (holdPhase < step)
            held = in;
        holdPhase = std::fmod (holdPhase + step, 1.0);
        return { quantise (held.l, s), quantise (held.r, s) };
    }
    static double quantise (double v, const Settings& s) noexcept
    {
        if (s.lofiBits >= 15.5) // 16: as it comes
            return v;
        if (s.lofiUnsigned) // steps from the bottom up: silence lands between two of them
        {
            const double step = std::floor (32767.0 / (std::exp2 (std::round (s.lofiBits)) - 1.0));
            return std::round ((v + 1.0) * 0.5 * 32767.0 / step) * step * 2.0 / 32767.0 - 1.0;
        }
        const double n = std::round (std::exp2 (s.lofiBits) * 0.5);
        return std::round (v * n) / n;
    }

    // Open for DUTY of every step, then closed.
    Frame gater (Frame in, const Settings& s, const SCurve& curve) noexcept
    {
        const double length = samplesFor (s.gateStep);
        const bool open = gatePhase + hair < s.gateDuty;
        if (open != gateOpen && gatePos >= gateFade) // very short parts wait for the last fade
        {
            gateOpen = open;
            // SMOOTH is a share of the shorter part, so it always gets all the
            // way open and closed. At least 1 ms, so it doesn't click.
            gateFade = (int) std::max (sr * 0.001, std::round (length * std::min (s.gateDuty, 1.0 - s.gateDuty) * s.gateSmooth));
            gatePos = 0;
        }
        double g = gateOpen ? 1.0 : 0.0;
        if (gatePos < gateFade)
        {
            const double c = curve ((double) gatePos++ / gateFade);
            g = gateOpen ? c : 1.0 - c;
        }
        gatePhase += 1.0 / length;
        if (gatePhase + hair >= 1.0)
            gatePhase -= 1.0;
        return { in.l * g, in.r * g };
    }

    // Grains play at normal speed (so pitch holds) while the point they start
    // from creeps through the recording.
    // Without KEEP PITCH that point is simply played, like slowed-down tape.
    Frame stretcher (Frame in, const Settings& s, const SCurve& curve) noexcept
    {
        record (in);
        const double env = follower.step ((std::abs (in.l) + std::abs (in.r)) * 0.5);
        const double speed = k1.step (s.strSpeed, smoothing);
        if (pitchKept <= 0.0) // the grains start over when they come back in
        {
            grain = {};
            grain.tail = (int) stretchPos;
        }
        Frame out;
        if (pitchKept > 0.0 || s.strKeepPitch)
            out = playGrain (s, env, curve);
        if (pitchKept < 1.0 || ! s.strKeepPitch)
            out = blend (playTape (speed, curve), out, pitchKept);
        pitchKept = std::clamp (pitchKept + (s.strKeepPitch ? 1.0 : -1.0) / (sr * 0.001), 0.0, 1.0);
        stretchPos = std::min (stretchPos + speed, (double) capacity);
        return out;
    }
    Frame playGrain (const Settings& s, double env, const SCurve& curve) noexcept
    {
        auto& g = grain;
        if (g.clock == 0)
        {
            g.length = std::max (1, (int) (sr * 0.001 * std::clamp (s.strGrain + env * s.strGm, 1.0, 100.0)));
            g.start = (int) stretchPos;
            g.fade = std::clamp ((int) (g.length * s.strSmooth), std::min ((int) (sr * 0.001), g.length), g.length);
        }
        Frame out = read (g.start + g.clock);
        if (g.clock < g.fade)
            out = blend (read (g.tail + g.clock), out, curve ((double) g.clock / g.fade));
        if (++g.clock >= g.length)
        {
            g.tail = g.start + g.length;
            g.clock = 0;
        }
        return out;
    }
    Frame playTape (double speed, const SCurve& curve) const noexcept
    {
        const int i = (int) stretchPos;
        const double f = stretchPos - i, gain = speed < 0.01 ? curve (speed * 100.0) : 1.0; // no stuck DC while stopped
        auto at = [&] (int ch, int k) { return read (ch, std::clamp (k, 0, written - 1)); };
        return { gain * catmullRom (at (0, i - 1), at (0, i), at (0, i + 1), at (0, i + 2), f),
                 gain * catmullRom (at (1, i - 1), at (1, i), at (1, i + 1), at (1, i + 2), f) };
    }

    double sr = 44100.0, span = 1.0, beat = 22050.0, smoothing = 1.0 / 64.0;
    int effect = 0, capacity = 0;
    std::array<std::vector<float>, 2> buffer, before; // since the trigger, and just before it
    int written = 0, numBefore = 0;
    long long clock = 0; // samples since the trigger

    Smoother k1, k2, k3, k4; // the effect's own smoothed knobs
    Follower follower;
    double phase = 0.0;                                     // modulator
    double tapePos = 0.0; double tapePhase = 0.0; bool tapeUp = false;
    int loopPos = 0, loopTail = 0, loopFade = 0, loopLength = 0; double glide = 0.0, level = 1.0; // retrigger
    double loopStart = 0.0, loopRate = 1.0, tailStart = 0.0, tailRate = 1.0;
    double sliceLeft = 0.0;                                 // shuffler
    int head = 0, tail = 0, headDir = 1, tailDir = 1, sliceFade = 0, sliceFadeLength = 0;
    int turnAt = 0;                                         // reverser, which shares the shuffler's playheads
    double holdPhase = 0.0; Frame held;                     // lofi
    double gatePhase = 0.0; bool gateOpen = true; int gatePos = 0, gateFade = 0; // gater
    struct Grain { int clock = 0, length = 1, fade = 1, start = 0, tail = 0; };
    Grain grain;
    double stretchPos = 0.0, pitchKept = 1.0;                              // stretcher

    OutputStrip strip;
};

// --- the Delay's echoes -----------------------------------------------------
// One line for every Delay region. It outlives the regions: when one ends, the
// line takes in nothing more and stops repeating, so what it holds is heard
// once more, over whatever plays next, and then it is empty. However high the
// feedback, the echoes are gone one delay time after the region.
class Echoes
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (auto& l : line)
            l.assign ((size_t) (sr * echoSeconds) + 8, 0.0f);
        smoothing = std::min (1.0, 44100.0 / sr / 64.0);
        damping = 1.0 - std::exp (-2.0 * pi * 8100.0 / sr);
        glide = 0.0005 * 44100.0 / sr;
        fadeStep = 1.0 / std::max (1.0, sr * 0.001);
        ringing = playing = false;
    }

    void start (const Settings& s, double beatSamples) noexcept
    {
        playing = true;
        configure (s, beatSamples);
        if (! ringing)
        {
            ringing = true;
            clock = 0;
            delay = target;
            feedback.value = s.delayFeedback;
            feed = repeat = 0.0;
            loudness = 1.0;
            damped = {};
            strip.start (settings, sr);
        }
        from = clock; // earlier echoes ring out, but don't repeat again
    }
    void stop() noexcept { playing = false; }
    void fadeOver (double samples) noexcept { fadeStep = 1.0 / std::max (1.0, samples); }
    void clear() noexcept { ringing = playing = false; }
    bool active() const noexcept { return ringing; }

    // Per block. The tail keeps the output settings its region ended on.
    void configure (const Settings& s, double beatSamples) noexcept
    {
        target = std::clamp (s.delayTime * beatSamples, sr * 0.001, sr * echoSeconds);
        if (playing)
            settings = s.strip[8];
    }

    Frame process (Frame in, const Settings& s) noexcept
    {
        delay += (target - delay) * glide; // like tape: a new time bends the pitch
        const double pos = (double) clock - delay;
        const auto i = (long long) std::floor (pos);

        // What goes in, and what repeats, open and close with the region's fade.
        feed = towards (feed, playing);
        repeat = towards (repeat, playing && pos >= (double) from);
        if (playing || feed > 0.0)
            last = clock;
        // Past the end of their region, echoes are heard at half their level. A
        // next region's own are at full level by the time they arrive.
        const bool own = playing && pos + 1.0 / fadeStep >= (double) from;
        loudness = std::clamp (loudness + (own ? 0.5 : -0.5) * fadeStep, 0.5, 1.0);

        const double level = feedback.step (s.delayFeedback, smoothing);
        const Frame echo { level * tap (0, i, pos - (double) i), level * tap (1, i, pos - (double) i) };
        damped.l += (echo.l * repeat - damped.l) * damping; // each repeat is darker
        damped.r += (echo.r * repeat - damped.r) * damping;
        const auto at = (size_t) (clock % (long long) line[0].size());
        line[0][at] = (float) (in.l * feed + damped.l);
        line[1][at] = (float) (in.r * feed + damped.r);
        ++clock;
        if (pos > (double) last + 1.0 / fadeStep) // everything has been heard
            ringing = false;
        return strip.process ({ echo.l * loudness, echo.r * loudness }, {}, settings);
    }

private:
    double towards (double gain, bool open) const noexcept { return std::clamp (gain + (open ? fadeStep : -fadeStep), 0.0, 1.0); }
    double tap (size_t ch, long long i, double fraction) const noexcept
    {
        auto at = [&] (long long k) // nothing before the first region started
        {
            return k < 0 || k >= clock ? 0.0 : (double) line[ch][(size_t) (k % (long long) line[ch].size())];
        };
        return catmullRom (at (i - 1), at (i), at (i + 1), at (i + 2), fraction);
    }

    double sr = 44100.0, smoothing = 1.0 / 64.0, damping = 0.65, glide = 0.0005, fadeStep = 0.02;
    std::array<std::vector<float>, 2> line;
    bool ringing = false, playing = false;
    long long clock = 0, from = 0, last = 0; // samples since the line was last empty
    double delay = 0.0, target = 0.0, feed = 0.0, repeat = 0.0, loudness = 1.0;
    Smoother feedback;
    Frame damped;
    OutputStrip strip;
    Settings::Strip settings;
};

// --- the engine -------------------------------------------------------------
class Engine
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate > 0.0 ? sampleRate : 44100.0;
        for (auto& v : voices)
            v.prepare (sr);
        echoes.prepare (sr);
        history.prepare ((int) (sr * historySeconds));
        fadeLength = shortFade = std::max (1, (int) (sr * 0.001));
        now = 0;
        reset();
    }

    void seed (std::uint32_t s) noexcept { rng.seed (s); }

    // Back to passing the input through, at once.
    void reset() noexcept
    {
        numEvents = 0;
        effects[0] = effects[1] = 0;
        echoes.clear();
        fade = fadeLength;
        cutShort = false;
        jumpFade = shortFade;
    }

    // Playback starts over: what played before it is out of reach.
    void forget() noexcept { history.heard = 0; }

    // Drops anything scheduled and fades back to the input now. Echoes ring out.
    void stop() noexcept
    {
        numEvents = 0;
        fire ({});
    }

    // Schedules an effect (1..9), or 0 to return to the input, `delay`
    // samples into the next process() call (or a later one).
    void trigger (int effect, double spanSamples, int delay) noexcept
    {
        if (numEvents == maxEvents) // never in practice: play the oldest now
        {
            fire (events[0]);
            std::move (events.begin() + 1, events.end(), events.begin());
            --numEvents;
        }
        Event e { now + std::max (0, delay), effect, spanSamples };
        int i = numEvents++;
        for (; i > 0 && events[(size_t) i - 1].at > e.at; --i)
            events[(size_t) i] = events[(size_t) i - 1];
        events[(size_t) i] = e;
    }

    int playingEffect() const noexcept { return effects[(size_t) current]; }

    void process (const float* inL, const float* inR, float* outL, float* outR, int numSamples,
                  const Settings& newSettings, double bpm) noexcept
    {
        settings = newSettings;
        beat = sr * 60.0 / std::max (1.0, bpm);
        for (size_t v = 0; v < 2; ++v)
            if (effects[v] > 0)
                voices[v].configure (settings, beat);
        echoes.configure (settings, beat);

        for (int i = 0; i < numSamples; ++i, ++now)
        {
            while (numEvents > 0 && events[0].at <= now)
            {
                fire (events[0]);
                std::move (events.begin() + 1, events.begin() + numEvents, events.begin());
                --numEvents;
            }
            const float l = inL[i], r = inR[i];
            history.push (l, r);
            if (effects[(size_t) current] == 0 && fade >= fadeLength && jumpFade >= shortFade && ! echoes.active()) // bit-exact while idle
            {
                outL[i] = l;
                outR[i] = r;
                continue;
            }
            const Frame in { (double) l, (double) r };
            Frame out = run (current, in);
            if (fade < fadeLength)
            {
                const Frame old = run (1 - current, in);
                const double g = curve ((double) fade++ / fadeLength);
                out = { old.l + (out.l - old.l) * g, old.r + (out.r - old.r) * g };
            }
            if (cutShort)
            {
                cutShort = false;
                jump = { heard.l - out.l, heard.r - out.r };
                jumpFade = 0;
            }
            if (jumpFade < shortFade)
            {
                const double g = 1.0 - curve ((double) jumpFade++ / shortFade);
                out = { out.l + jump.l * g, out.r + jump.r * g };
            }
            heard = out;
            if (echoes.active())
            {
                const Frame echo = echoes.process (in, settings);
                out = { out.l + echo.l, out.r + echo.r };
            }
            outL[i] = (float) out.l;
            outR[i] = (float) out.r;
        }
    }

private:
    struct Event
    {
        long long at = 0;
        int effect = 0;
        double span = 0.0;
    };

    Frame run (int v, Frame in) noexcept
    {
        return effects[(size_t) v] > 0 ? voices[(size_t) v].process (in, history, settings, curve, rng) : in;
    }

    // The old voice (or the input) fades out as the new one comes in, over
    // SMOOTH's time but no longer than the region. There are only two voices, so
    // an event that still catches a fade under way drops the older one and
    // smooths over the jump that leaves.
    void fire (const Event& e) noexcept
    {
        double length = sr * 0.001 * std::max (1.0, settings.smooth);
        if (e.span > 0.0)
            length = std::min (length, std::max (sr * 0.001, e.span));
        echoes.fadeOver (length);
        if (e.effect == 8)
            echoes.start (settings, beat);
        else
            echoes.stop();
        if (e.effect == 0 && effects[(size_t) current] == 0)
            return;
        cutShort = fade > 0 && fade < fadeLength;
        fadeLength = std::max (1, (int) length);
        current = 1 - current;
        effects[(size_t) current] = e.effect;
        if (e.effect > 0)
            voices[(size_t) current].start (e.effect, e.span, settings, beat);
        if (e.effect == 3)
            voices[(size_t) current].remember (history.ring, history.end);
        fade = 0;
    }

    static constexpr int maxEvents = 64;
    double sr = 44100.0, beat = 22050.0;
    long long now = 0;
    SCurve curve;
    Random rng;
    Settings settings;
    std::array<Voice, 2> voices;
    Echoes echoes;
    History history;
    std::array<int, 2> effects {};
    int current = 0, fade = 0, fadeLength = 44, shortFade = 44, jumpFade = 44; // the short one is 1 ms
    bool cutShort = false;
    Frame heard, jump;
    std::array<Event, maxEvents> events {};
    int numEvents = 0;
};
} // namespace glitch2
