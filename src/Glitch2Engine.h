#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

// The "Glitch 2" versions of the nine effects: an independent implementation
// of how Glitch 2's effects behave, for A/B comparison with the Pd versions.
// Free of JUCE so it can be tested on its own.
//
// The engine sits in front of the Pd patch's dry path. While no Glitch 2
// effect is playing it passes the input through untouched; a trigger fades
// from there into the effect over 1 ms, and back again at the end. Like the
// original, every effect starts from a clean state at its trigger: it only
// knows the audio since the region began (so a region shorter than, say, the
// delay time plays no echo).
namespace glitch2
{
constexpr double pi = 3.14159265358979323846;
constexpr double tapeSeconds = 15.0; // recording length: the longest TapeStop / Stretcher region
constexpr double retrigLookback = 4.6; // seconds: the longest repeat, 1/4D, at 20 BPM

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

inline int indexOf (const NoteList& notes, const std::string& name)
{
    for (size_t i = 0; i < notes.size(); ++i)
        if (notes[i].name == name)
            return (int) i;
    return 0;
}

// --- settings ---------------------------------------------------------------
constexpr int maxGateSteps = 16;

struct Settings
{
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
    // 4 Shuffler: slice lengths as powers of two (4 = 1/16), feel 0 straight 1 triplet 2 dotted
    int shufMin = 4, shufMax = 2, shufFeel = 0;
    double shufChance = 1.0, shufRange = 2.0, shufRepeat = 0.0, shufReverse = 0.0;
    // 5 Reverser
    double revTime = -0.5, revA = 0.0, revB = 1.0;
    // 6 Crusher (Lofi)
    double lofiFreq = 11025.0, lofiBits = 8.0, lofiFm = 0.0, lofiAttack = 2.5, lofiRelease = 25.0;
    bool lofiUnsigned = false;
    // 7 Gater
    double gateSmooth = 0.05, gateStep = 0.125;
    int gateSteps = 8;
    std::array<float, maxGateSteps> gateLevels {};
    // 8 Delay
    double delayTime = 0.25, delaySlew = 0.5, delayFeedback = 0.5, delaySend = 0.5, delayReturn = 1.0, delaySpread = 0.0;
    // 9 Stretcher
    double strSpeed = 0.25, strGrain = 25.0, strSmooth = 0.5, strJitter = 0.0, strGm = 0.0; // grain, gm in ms
    double strAttack = 2.5, strRelease = 25.0;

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
        delayLimit = (int) (sr * 60.0 / 32.0 * 1.5);     // longest echo, ~2.8 s
        shuffleLength = std::min (capacity, (int) (sr * 60.0 / 32.0 * 4.0)); // 7.5 s
        smoothing = std::min (1.0, 44100.0 / sr / 64.0);
    }

    // Starts an effect from a clean state. spanSamples: the region's length.
    void start (int newEffect, double spanSamples, const Settings& s, double beatSamples, Random& rng) noexcept
    {
        effect = newEffect;
        span = std::max (1.0, spanSamples);
        beat = beatSamples;
        written = 0;
        clock = 0;
        follower = {};
        for (auto& f : ladder)
            f = {};
        const auto& st = s.strip[(size_t) effect];
        freq.value = st.freq;
        const auto pan = panGains (st);
        gainL.value = pan.l;
        gainR.value = pan.r;
        mix.value = st.mix;

        phase = pi / 2.0;
        tapePos = 0.0;
        tapeClock = 0;
        tapeUp = s.tapeMode >= 2;
        loopPos = loopTail = loopFade = loopLength = 0;
        loopRate = tailRate = 1.0;
        loopStart = tailStart = 0.0;
        numBefore = 0;
        glide = 0.0;
        level = 1.0;
        revPos = 0;
        revBack = false;
        holdPhase = 0.0;
        held = {};
        gateIndex = -1;
        gateFrom = gateTo = 1.0;
        gatePos = gateFade = 0;
        grains = {};
        stretchPos = 0.0;
        sliceClock = 0;
        sliceStart = 0;
        head = tail = 0;
        headDir = tailDir = 1;
        sliceFade = sliceFadeLength = 0;
        k1.value = effect == 2 ? s.modFreq : effect == 6 ? s.lofiFreq : s.delayFeedback;
        k2.value = effect == 2 ? s.modDepth : s.delaySend;
        k3.value = effect == 2 ? s.modOsc : s.delayReturn;
        if (effect == 4)
            pickSlice (s, rng);
        configure (s, beatSamples);
        delayNow[0] = delayTarget[0];
        delayNow[1] = delayTarget[1];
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
        else if (effect == 8)
        {
            const double time = samplesFor (s.delayTime);
            const double longer = time * (1.0 + 0.5 * std::abs (s.delaySpread));
            delayTarget[0] = std::clamp (s.delaySpread < 0.0 ? longer : time, sr * 0.001, delayLimit - 4.0);
            delayTarget[1] = std::clamp (s.delaySpread > 0.0 ? longer : time, sr * 0.001, delayLimit - 4.0);
            delayCoeff = std::clamp (s.delaySlew * s.delaySlew * 0.002 * 44100.0 / sr, 0.00001, 0.002);
        }
    }

    Frame process (Frame in, const Settings& s, const SCurve& curve, Random& rng) noexcept
    {
        Frame wet = in;
        switch (effect)
        {
            case 1: wet = tapeStop (in, s, curve); break;
            case 2: wet = modulator (in, s); break;
            case 3: wet = retrigger (in, s, curve); break;
            case 4: wet = shuffler (in, s, curve, rng); break;
            case 5: wet = reverser (in, s); break;
            case 6: wet = lofi (in, s); break;
            case 7: wet = gater (in, s, curve); break;
            case 8: wet = delay (in, s); break;
            case 9: wet = stretcher (in, s, curve, rng); break;
            default: return in;
        }
        const auto out = outputStrip (wet, in, s.strip[(size_t) effect]);
        ++clock;
        return out;
    }

private:
    double samplesFor (double beats) const noexcept { return std::max (1.0, beats < 0.0 ? -beats * span : beats * beat); }

    static Frame panGains (const Settings::Strip& st) noexcept
    {
        const double p = std::clamp (0.5 * (st.pan + 1.0), 0.0, 1.0);
        const double root2 = 1.4142135623730951;
        return { std::sqrt (1.0 - p) * root2 * st.gain, std::sqrt (p) * root2 * st.gain };
    }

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
        const double ramp = curve ((double) tapeClock / length);
        const double rate = tapeUp ? ramp : 1.0 - ramp;
        const double gain = rate < 0.01 ? curve (rate * 100.0) : 1.0; // no stuck DC while stopped

        const int i = std::min ((int) tapePos, written - 1);
        const double f = tapePos - std::floor (tapePos);
        double out[2];
        for (int ch = 0; ch < 2; ++ch)
            out[ch] = gain * catmullRom (read (ch, std::max (0, i - 3)), read (ch, std::max (0, i - 2)),
                                         read (ch, std::max (0, i - 1)), read (ch, i), f);
        tapePos = std::min (tapePos + rate, (double) (capacity - 1));
        if ((double) tapeClock < length)
            ++tapeClock;
        else if (s.tapeMode == 0 || s.tapeMode == 2) // stop/start and start/stop keep cycling
        {
            tapeUp = ! tapeUp;
            tapeClock = 0;
        }
        return { out[0], out[1] };
    }

    Frame modulator (Frame in, const Settings& s) noexcept
    {
        const double env = follower.step ((std::abs (in.l) + std::abs (in.r)) * 0.5);
        const double f = std::clamp (k1.step (s.modFreq, smoothing) + env * s.modFm, std::min (1.0, s.modFreq), 5000.0);
        const double depth = k2.step (s.modDepth, smoothing), osc = k3.step (s.modOsc, smoothing);
        const double half = s.modSpread * pi / 2.0;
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

    // Slices: at each boundary, replay the last slice, dig up an earlier one,
    // or play live; then maybe backwards.
    void pickSlice (const Settings& s, Random& rng) noexcept
    {
        const int lo = std::min (s.shufMin, s.shufMax), hi = std::max (s.shufMin, s.shufMax);
        const double power = std::round (lo + rng.next() * (hi - lo));
        const double feel = s.shufFeel == 1 ? 1.0 / 1.5 : s.shufFeel == 2 ? 1.5 : 1.0;
        const double length = std::max (sr * 0.002, 4.0 * beat * feel / std::exp2 (power));
        sliceLength = std::max (1, (int) std::lround (length));
        const double reach = std::min ({ s.shufRange * beat, (double) written, (double) shuffleLength });
        const int choices = (int) (reach / length);
        sliceStart = written - (int) std::lround (length * std::round (rng.next() * choices));
    }
    double readRing (int ch, int i) const noexcept
    {
        i %= shuffleLength;
        return (double) buffer[(size_t) ch][(size_t) (i < 0 ? i + shuffleLength : i)];
    }
    Frame shuffler (Frame in, const Settings& s, const SCurve& curve, Random& rng) noexcept
    {
        // `written` counts on past the ring's length here; positions wrap.
        const int now = written % shuffleLength;
        buffer[0][(size_t) now] = (float) in.l;
        buffer[1][(size_t) now] = (float) in.r;

        if (sliceClock == 0)
        {
            if (rng.next() >= s.shufRepeat)
            {
                if (rng.next() < s.shufChance)
                    pickSlice (s, rng);
                else
                    sliceStart = written;
            }
            sliceStart = std::clamp (sliceStart, std::max (0, written - shuffleLength + 1), written);
            tail = sliceStart;
            tailDir = rng.next() < s.shufReverse ? -1 : 1;
            // Bigger jumps in the waveform get longer crossfades, 0.25 to 2 ms.
            const double jump = std::abs (readRing (0, head) - readRing (0, tail)) * 0.25;
            const double shape = (std::pow (16.0, std::pow (jump, 0.1)) - 1.0) / 15.0;
            sliceFadeLength = sliceFade = std::max (1, (int) std::lround (sr * (0.00025 + 0.00175 * (jump > 0.0 ? shape : 0.0))));
        }

        Frame out { readRing (0, head), readRing (1, head) };
        if (sliceFade > 0)
        {
            const Frame next { readRing (0, tail), readRing (1, tail) };
            out = blend (out, next, curve ((double) (sliceFadeLength - sliceFade) / sliceFadeLength));
            advance (tail, tailDir);
            if (--sliceFade == 0)
            {
                head = tail;
                headDir = tailDir;
            }
            else
                advance (head, headDir);
        }
        else
            advance (head, headDir);

        ++written;
        if (++sliceClock >= sliceLength)
            sliceClock = 0;
        return out;
    }
    void advance (int& position, int& direction) const noexcept
    {
        position += direction;
        if (position < 0) // reached the start of the recording: turn around
        {
            position = 0;
            direction = 1;
        }
    }

    // Out and back between two points of the recording.
    Frame reverser (Frame in, const Settings& s) noexcept
    {
        record (in);
        const double time = std::min (samplesFor (s.revTime), capacity - 1.0);
        const int a = (int) (time * std::min (s.revA, s.revB));
        const int b = (int) (time * std::max (s.revA, s.revB));
        const Frame out = read (revPos);
        if (! revBack)
        {
            if (revPos < b)
                revPos = std::min (revPos + 1, written);
            else
                revBack = true;
        }
        else if (revPos > a)
            --revPos;
        else
            revBack = false;
        return out;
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
        if (s.lofiBits >= 13.0)
            return v;
        if (s.lofiUnsigned) // steps from the bottom up: silence lands between two of them
        {
            const double step = std::floor (32767.0 / (std::exp2 (std::round (s.lofiBits)) - 1.0));
            return std::round ((v + 1.0) * 0.5 * 32767.0 / step) * step * 2.0 / 32767.0 - 1.0;
        }
        const double n = std::round (std::exp2 (s.lofiBits) * 0.5);
        return std::round (v * n) / n;
    }

    Frame gater (Frame in, const Settings& s, const SCurve& curve) noexcept
    {
        const double length = samplesFor (s.gateStep);
        const int index = (int) std::fmod (std::floor ((double) clock / length), std::clamp (s.gateSteps, 1, maxGateSteps));
        const double target = (double) s.gateLevels[(size_t) index];
        if (index != gateIndex && (gatePos == 0 || gatePos >= gateFade))
        {
            gateIndex = index;
            gateFade = std::max ((int) std::max (1.0, sr * 0.001), (int) std::lround (length * s.gateSmooth));
            gatePos = 0;
            gateFrom = gateTo;
            gateTo = target;
        }
        double g = gateTo;
        if (gatePos < gateFade)
        {
            const double c = curve ((double) gatePos / gateFade);
            g = gateTo * c + gateFrom * (1.0 - c);
            ++gatePos;
        }
        else if (index == gateIndex) // a level edited while its step sounds
        {
            gateTo += (target - gateTo) * smoothing;
            g = gateTo;
        }
        return { in.l * g, in.r * g };
    }

    Frame delay (Frame in, const Settings& s) noexcept
    {
        const double feedback = k1.step (s.delayFeedback, smoothing), send = k2.step (s.delaySend, smoothing),
                     back = k3.step (s.delayReturn, smoothing);
        const double dry[2] = { in.l, in.r };
        double out[2];
        const int size = delayLimit;
        for (int ch = 0; ch < 2; ++ch)
        {
            delayNow[ch] += (delayTarget[ch] - delayNow[ch]) * delayCoeff;
            const double pos = (double) clock - delayNow[ch];
            const auto i = (long long) std::floor (pos);
            auto tap = [&] (long long k) // nothing before the region started
            {
                return k < 0 || k >= clock ? 0.0 : (double) buffer[(size_t) ch][(size_t) (k % size)];
            };
            const double y = catmullRom (tap (i - 1), tap (i), tap (i + 1), tap (i + 2), pos - (double) i);
            buffer[(size_t) ch][(size_t) (clock % size)] = (float) (send * dry[ch] + feedback * y);
            out[ch] = dry[ch] + back * y;
        }
        return { out[0], out[1] };
    }

    // Grains play at normal speed (so pitch holds) while the point they start
    // from creeps through the recording. Each channel has its own grain clock.
    Frame stretcher (Frame in, const Settings& s, const SCurve& curve, Random& rng) noexcept
    {
        record (in);
        const double env = follower.step ((std::abs (in.l) + std::abs (in.r)) * 0.5);
        double out[2];
        for (int ch = 0; ch < 2; ++ch)
        {
            auto& g = grains[(size_t) ch];
            if (g.clock == 0)
            {
                const double ms = s.strGrain + env * s.strGm;
                const double spread = ms * (1.0 - s.strJitter) + rng.next() * ms * 2.0 * s.strJitter;
                g.length = std::max (1, (int) (sr * 0.001 * std::clamp (spread, 1.0, 100.0)));
                g.start = (int) stretchPos;
                g.fade = std::clamp ((int) (g.length * s.strSmooth), std::min ((int) (sr * 0.001), g.length), g.length);
            }
            double v = read (ch, g.start + g.clock);
            if (g.clock < g.fade)
            {
                const double c = curve ((double) g.clock / g.fade);
                v = v * c + read (ch, g.tail + g.clock) * (1.0 - c);
            }
            if (++g.clock >= g.length)
            {
                g.tail = g.start + g.length;
                g.clock = 0;
            }
            out[ch] = v;
        }
        stretchPos = std::min (stretchPos + s.strSpeed, (double) capacity);
        return { out[0], out[1] };
    }

    Frame outputStrip (Frame wet, Frame dry, const Settings::Strip& st) noexcept
    {
        freq.step (st.freq, smoothing);
        if ((clock & 15) == 0 && st.filter > 0)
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

    double sr = 44100.0, span = 1.0, beat = 22050.0, smoothing = 1.0 / 64.0;
    int effect = 0, capacity = 0, shuffleLength = 1, delayLimit = 1;
    std::array<std::vector<float>, 2> buffer, before; // since the trigger, and just before it
    int written = 0, numBefore = 0;
    long long clock = 0; // samples since the trigger

    Smoother k1, k2, k3; // the effect's own smoothed knobs
    Follower follower;
    double phase = 0.0;                                     // modulator
    double tapePos = 0.0; int tapeClock = 0; bool tapeUp = false;
    int loopPos = 0, loopTail = 0, loopFade = 0, loopLength = 0; double glide = 0.0, level = 1.0; // retrigger
    double loopStart = 0.0, loopRate = 1.0, tailStart = 0.0, tailRate = 1.0;
    int sliceClock = 0, sliceLength = 1, sliceStart = 0, head = 0, tail = 0, headDir = 1, tailDir = 1,
        sliceFade = 0, sliceFadeLength = 0;                 // shuffler
    int revPos = 0; bool revBack = false;                   // reverser
    double holdPhase = 0.0; Frame held;                     // lofi
    int gateIndex = -1, gatePos = 0, gateFade = 0; double gateFrom = 1.0, gateTo = 1.0; // gater
    double delayTarget[2] = {}, delayNow[2] = {}, delayCoeff = 0.001;
    struct Grain { int clock = 0, length = 1, fade = 1, start = 0, tail = 0; };
    std::array<Grain, 2> grains {};
    double stretchPos = 0.0;                                // stretcher

    std::array<Ladder, 2> ladder {};
    static constexpr double filterQ = 0.2; // Glitch 2's default; not adjustable here
    Smoother freq, gainL, gainR, mix;
    double pole = 0.5, res = 0.0;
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
        for (auto& p : past)
            p.assign ((size_t) (sr * retrigLookback) + 1, 0.0f);
        pastEnd = 0;
        fadeLength = std::max (1, (int) (sr * 0.001));
        now = 0;
        reset();
    }

    void seed (std::uint32_t s) noexcept { rng.seed (s); }

    // Back to passing the input through, at once.
    void reset() noexcept
    {
        numEvents = 0;
        effects[0] = effects[1] = 0;
        fade = fadeLength;
    }

    // Drops anything scheduled and fades back to the input now.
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

        for (int i = 0; i < numSamples; ++i, ++now)
        {
            while (numEvents > 0 && events[0].at <= now)
            {
                fire (events[0]);
                std::move (events.begin() + 1, events.begin() + numEvents, events.begin());
                --numEvents;
            }
            const float l = inL[i], r = inR[i];
            past[0][pastEnd] = l;
            past[1][pastEnd] = r;
            if (++pastEnd == past[0].size())
                pastEnd = 0;
            if (effects[(size_t) current] == 0 && fade >= fadeLength) // bit-exact while idle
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
        return effects[(size_t) v] > 0 ? voices[(size_t) v].process (in, settings, curve, rng) : in;
    }

    // The old voice (or the input) fades out over 1 ms as the new one comes in.
    void fire (const Event& e) noexcept
    {
        if (e.effect == 0 && effects[(size_t) current] == 0)
            return;
        current = 1 - current;
        effects[(size_t) current] = e.effect;
        if (e.effect > 0)
            voices[(size_t) current].start (e.effect, e.span, settings, beat, rng);
        if (e.effect == 3)
            voices[(size_t) current].remember (past, pastEnd);
        fade = 0;
    }

    static constexpr int maxEvents = 64;
    double sr = 44100.0, beat = 22050.0;
    long long now = 0;
    SCurve curve;
    Random rng;
    Settings settings;
    std::array<Voice, 2> voices;
    std::array<std::vector<float>, 2> past; // the latest input, a ring
    size_t pastEnd = 0;
    std::array<int, 2> effects {};
    int current = 0, fade = 0, fadeLength = 44;
    std::array<Event, maxEvents> events {};
    int numEvents = 0;
};
} // namespace glitch2
