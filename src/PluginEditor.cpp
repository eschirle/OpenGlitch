#include "PluginEditor.h"

#include "BinaryData.h"

#include <algorithm>

// Normally injected by CMake from the project version; the fallback keeps
// ad-hoc builds (IDEs, single-file syntax checks) compiling.
#ifndef OPENGLITCH_VERSION
 #define OPENGLITCH_VERSION "0.0.0-dev"
#endif

namespace glitch
{
static juce::Typeface::Ptr uiTypeface (bool bold)
{
    static const auto regular = juce::Typeface::createSystemTypefaceFor (
        BinaryData::SpaceMonoRegular_ttf, BinaryData::SpaceMonoRegular_ttfSize);
    static const auto heavy = juce::Typeface::createSystemTypefaceFor (
        BinaryData::SpaceMonoBold_ttf, BinaryData::SpaceMonoBold_ttfSize);
    return bold ? heavy : regular;
}

juce::Font logoFont (float height)
{
    static const auto tf = juce::Typeface::createSystemTypefaceFor (
        BinaryData::RubikGlitchRegular_ttf, BinaryData::RubikGlitchRegular_ttfSize);
    return juce::Font (juce::FontOptions (tf).withHeight (height));
}

juce::Colour effectColour (int effectIndex)
{
    switch (effectIndex)
    {
        case 1:  return juce::Colour (0xff4fc3f7); // TapeStop  - sky blue
        case 2:  return juce::Colour (0xffb388ff); // Modulator - violet
        case 3:  return juce::Colour (0xffffb300); // Retrigger - amber
        case 4:  return juce::Colour (0xff8bc34a); // Shuffler  - lime
        case 5:  return juce::Colour (0xfff06292); // Reverser  - pink
        case 6:  return juce::Colour (0xffef5350); // Crusher   - red
        case 7:  return juce::Colour (0xffffee58); // Gater     - yellow
        case 8:  return juce::Colour (0xff4db6ac); // Delay     - teal
        case 9:  return juce::Colour (0xff7986cb); // Stretcher - indigo
        default: return palette::cellOff;
    }
}

const char* effectName (int effectIndex)
{
    static const char* names[] = { "Dry", "TapeStop", "Modulator", "Retrigger", "Shuffler",
                                   "Reverser", "Crusher", "Gater", "Delay", "Stretcher" };
    return (effectIndex >= 0 && effectIndex <= 9) ? names[effectIndex] : "?";
}

static const char* effectBlurb (int effectIndex)
{
    switch (effectIndex)
    {
        case 1: return "Slows the tape to a stop, like pulling the plug on a turntable.";
        case 2: return "Ring modulator: slow frequencies pulse, fast ones turn drums into robot bells.";
        case 3: return "Repeats the start of the region. Glide the length or shift the pitch for stutters.";
        case 4: return "Swaps this step for a randomly chosen earlier one. Range sets how far back it digs.";
        case 5: return "Plays the last moments backwards. Split LEFT and RIGHT for ping-pong reversals.";
        case 6: return "Decimates the sample rate and bit depth, then drives the wreckage into a hard clip.";
        case 7: return "Chops the step into rhythmic slices. Duty sets the size of the holes.";
        case 8: return "Tempo-synced echo with damped feedback. Time is measured in steps.";
        case 9: return "Drags the step at reduced speed, tape-style. Half speed is an octave down.";
        default: return "Untouched audio. Drop an effect onto the timeline to glitch this spot.";
    }
}

static const char* glitch2Blurb (int effectIndex)
{
    switch (effectIndex)
    {
        case 4: return "Keeps replaying random slices from earlier in the region, so it needs one longer than a slice.";
        case 5: return "Plays forwards to point B, then back to A, over and over. Time sets the distance.";
        case 6: return "Lo-fi sampler: lower sample rate and bit depth. FM lets the input level push the rate.";
        case 7: return "Steps through the levels you draw, gliding between them.";
        case 8: return "Echoes with a gliding time. They stop with the region, so it needs one longer than TIME.";
        case 9: return "Slows time with short grains and keeps the pitch.";
        default: return effectBlurb (effectIndex); // only one version
    }
}
} // namespace glitch

// ---------------------------------------------------------------------------
// Look and feel
// ---------------------------------------------------------------------------
juce::Typeface::Ptr OpenGlitchLookAndFeel::getTypefaceForFont (const juce::Font& font)
{
    return glitch::uiTypeface (font.isBold());
}

OpenGlitchLookAndFeel::OpenGlitchLookAndFeel()
{
    using namespace glitch::palette;
    setColour (juce::ResizableWindow::backgroundColourId, bg);
    setColour (juce::Label::textColourId, text);
    setColour (juce::Slider::textBoxTextColourId, textDim);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (0xff4fc3f7));
    setColour (juce::TextButton::buttonColourId, juce::Colour (0xff262b33));
    setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffe53935));
    setColour (juce::TextButton::textColourOffId, textDim);
    setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff262b33));
    setColour (juce::ComboBox::textColourId, text);
    setColour (juce::ComboBox::outlineColourId, cellStroke);
    setColour (juce::ComboBox::arrowColourId, textDim);
    setColour (juce::PopupMenu::backgroundColourId, panel);
    setColour (juce::PopupMenu::textColourId, text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xffffb300));
    setColour (juce::PopupMenu::highlightedTextColourId, bg);
    setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xff262b33));
    setColour (juce::TooltipWindow::textColourId, text);
    setColour (juce::TooltipWindow::outlineColourId, cellStroke);
}

void OpenGlitchLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                              float sliderPos, float rotaryStartAngle,
                                              float rotaryEndAngle, juce::Slider& slider)
{
    using namespace glitch::palette;
    auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (4.0f);
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);
    const auto fill = slider.findColour (juce::Slider::rotarySliderFillColourId);

    // Original-Glitch-style knob: a near-black disc with a thick flat donut
    // wedge painted on the face from min to the current value. No needle.
    const juce::Rectangle<float> face (centre.x - radius, centre.y - radius,
                                       radius * 2.0f, radius * 2.0f);
    juce::ColourGradient sheen (juce::Colour (0xff1e2126), centre.x, face.getY(),
                                juce::Colour (0xff121418), centre.x, face.getBottom(), false);
    g.setGradientFill (sheen);
    g.fillEllipse (face);
    g.setColour (juce::Colour (0xff090a0c));
    g.drawEllipse (face, 1.6f);

    const auto donut = face.reduced (radius * 0.20f);
    constexpr float hole = 0.45f; // inner-circle proportion of the wedge

    juce::Path track;
    track.addPieSegment (donut, rotaryStartAngle, rotaryEndAngle, hole);
    g.setColour (juce::Colour (0xff363c46));
    g.fillPath (track);

    juce::Path value;
    value.addPieSegment (donut, rotaryStartAngle, angle, hole);
    g.setColour (fill);
    g.fillPath (value);
}

void OpenGlitchLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                                              float sliderPos, float minSliderPos, float maxSliderPos,
                                              juce::Slider::SliderStyle style, juce::Slider& slider)
{
    using namespace glitch::palette;

    // Console-fader treatment: a recessed slot with scale ticks, a lit value
    // bar, and a machined cap that casts a shadow so it sits above the panel.
    const auto fill = slider.findColour (juce::Slider::rotarySliderFillColourId);

    auto drawCap = [&g, &fill] (juce::Rectangle<float> cap, bool horizontal)
    {
        juce::DropShadow (juce::Colours::black.withAlpha (0.55f), 5, { 0, 2 })
            .drawForRectangle (g, cap.toNearestInt());
        juce::ColourGradient metal (juce::Colour (0xffd9dee5), cap.getCentreX(), cap.getY(),
                                    juce::Colour (0xff868d98), cap.getCentreX(), cap.getBottom(), false);
        g.setGradientFill (metal);
        g.fillRoundedRectangle (cap, 3.0f);
        g.setColour (juce::Colour (0xff14161a));
        g.drawRoundedRectangle (cap, 3.0f, 1.0f);
        g.setColour (juce::Colours::white.withAlpha (0.4f));
        g.fillRect (cap.getX() + 2.5f, cap.getY() + 1.2f, cap.getWidth() - 5.0f, 1.0f);
        g.setColour (fill.darker (0.1f));
        if (horizontal)
            g.fillRect (cap.getCentreX() - 1.0f, cap.getY() + 2.5f, 2.0f, cap.getHeight() - 5.0f);
        else
            g.fillRect (cap.getX() + 2.5f, cap.getCentreY() - 1.0f, cap.getWidth() - 5.0f, 2.0f);
    };

    if (style == juce::Slider::LinearHorizontal)
    {
        const float cy = (float) y + (float) height * 0.5f;

        juce::Rectangle<float> slot ((float) x, cy - 3.5f, (float) width, 7.0f);
        g.setColour (juce::Colour (0xff0c0e11));
        g.fillRoundedRectangle (slot, 3.5f);
        g.setColour (juce::Colours::white.withAlpha (0.07f)); // bottom lip catches the light
        g.fillRect (slot.getX(), slot.getBottom(), slot.getWidth(), 1.0f);

        g.setColour (juce::Colours::white.withAlpha (0.10f));
        for (int t = 0; t <= 4; ++t)
        {
            const float tx = (float) x + (float) width * (float) t * 0.25f;
            g.fillRect (tx - 0.5f, cy - 8.0f, 1.0f, 3.5f);
            g.fillRect (tx - 0.5f, cy + 4.5f, 1.0f, 3.5f);
        }

        if (sliderPos > (float) x + 1.0f)
        {
            juce::Rectangle<float> lit ((float) x + 1.0f, cy - 2.0f, sliderPos - (float) x - 1.0f, 4.0f);
            g.setColour (fill.withAlpha (0.25f));
            g.fillRoundedRectangle (lit.expanded (0.0f, 2.0f), 4.0f);
            juce::ColourGradient charge (fill.withAlpha (0.45f), (float) x, cy, fill, sliderPos, cy, false);
            g.setGradientFill (charge);
            g.fillRoundedRectangle (lit, 2.0f);
        }

        drawCap ({ sliderPos - 6.5f, cy - 10.0f, 13.0f, 20.0f }, true);
        return;
    }

    if (style != juce::Slider::LinearVertical)
    {
        juce::LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos,
                                                minSliderPos, maxSliderPos, style, slider);
        return;
    }

    const float cx = (float) x + (float) width * 0.5f;
    const float bottom = (float) y + (float) height;

    juce::Rectangle<float> slot (cx - 3.5f, (float) y, 7.0f, (float) height);
    g.setColour (juce::Colour (0xff0c0e11));
    g.fillRoundedRectangle (slot, 3.5f);
    g.setColour (juce::Colours::white.withAlpha (0.07f));
    g.fillRect (slot.getX(), slot.getBottom(), slot.getWidth(), 1.0f);

    g.setColour (juce::Colours::white.withAlpha (0.10f));
    for (int t = 0; t <= 4; ++t)
    {
        const float ty = (float) y + (float) height * (float) t * 0.25f;
        g.fillRect (cx - 8.0f, ty - 0.5f, 3.5f, 1.0f);
        g.fillRect (cx + 4.5f, ty - 0.5f, 3.5f, 1.0f);
    }

    if (sliderPos < bottom - 1.0f)
    {
        juce::Rectangle<float> lit (cx - 2.0f, sliderPos, 4.0f, bottom - 1.0f - sliderPos);
        g.setColour (fill.withAlpha (0.25f));
        g.fillRoundedRectangle (lit.expanded (2.0f, 0.0f), 4.0f);
        juce::ColourGradient charge (fill, cx, sliderPos, fill.withAlpha (0.45f), cx, bottom, false);
        g.setGradientFill (charge);
        g.fillRoundedRectangle (lit, 2.0f);
    }

    drawCap ({ cx - 10.0f, sliderPos - 6.5f, 20.0f, 13.0f }, false);
}

// ---------------------------------------------------------------------------
// Timeline model
// ---------------------------------------------------------------------------
namespace timeline
{
namespace
{
    bool isEffect (int v) noexcept { return v >= 1 && v <= 9; }

    // The region that sounds at the loop's last tick (wrap-around owner).
    int ownerIndex (const Regions& rs, std::int32_t wrapLength)
    {
        for (size_t i = 0; i < rs.size(); ++i)
            if (! rs[i].continuation && rs[i].contains (wrapLength - 1))
                return (int) i;
        return -1;
    }

    // Overwrite [r.start, r.end()): trim what it overlaps, keep the tails.
    void insertInto (Regions& rs, Region r)
    {
        glitch::replaceRange (rs, r.start, r.end(), { r });
    }

    // Sorted, and a continuation survives only while the region it continues
    // still reaches the loop end with the same effect; otherwise it becomes a
    // region of its own, so nothing changes colour behind the user's back.
    Regions finish (Regions rs, const Limits& limits)
    {
        std::stable_sort (rs.begin(), rs.end(), [] (const Region& a, const Region& b) { return a.start < b.start; });
        for (size_t i = 0; i < rs.size(); ++i)
        {
            if (! rs[i].continuation)
                continue;
            const int owner = i == 0 && limits.wrapLength > 0 ? ownerIndex (rs, limits.wrapLength) : -1;
            if (i != 0 || owner < 0 || rs[(size_t) owner].effect != rs[i].effect)
                rs[i].continuation = false;
        }
        glitch::normalise (rs, limits.size);
        return rs;
    }

    // Within the lane, at least a tick long, and no longer than its effect allows.
    Region clampRegion (Region r, const Limits& limits)
    {
        r.start = juce::jlimit (0, juce::jmax (0, limits.size - 1), r.start);
        r.length = juce::jlimit (1, juce::jmax (1, limits.size - r.start), r.length);
        r.length = juce::jmin (r.length, juce::jmax (1, limits.longest (r.effect)));
        return r;
    }
} // namespace

int regionAt (const Regions& regions, std::int64_t tick)
{
    return glitch::regionIndexAt (regions, tick);
}

Regions inserted (const Regions& rs, const Limits& limits, Region region)
{
    auto out = rs;
    region.continuation = false;
    insertInto (out, clampRegion (region, limits));
    return finish (out, limits);
}

Regions drawn (const Regions& rs, const Limits& limits, int effect, std::int32_t from, std::int32_t to)
{
    const auto lo = juce::jmin (from, to), hi = juce::jmax (from, to);
    return inserted (rs, limits, { lo, juce::jmax (1, hi - lo), (std::int8_t) effect, false });
}

Regions dropped (const Regions& rs, const Limits& limits, int effect, std::int32_t start, std::int32_t length)
{
    const int idx = regionAt (rs, start);
    if (idx >= 0)
        return recoloured (rs, limits, rs[(size_t) idx].start, effect);
    return inserted (rs, limits, { start, length, (std::int8_t) effect, false });
}

Regions moved (const Regions& rs, const Limits& limits, std::int32_t regionTick, std::int32_t newStart)
{
    auto out = rs;
    const int idx = regionAt (out, regionTick);
    if (idx < 0)
        return rs;
    auto r = out[(size_t) idx];
    out.erase (out.begin() + idx);
    r.start = juce::jlimit (0, juce::jmax (0, limits.size - r.length), newStart);
    r.continuation = false;
    insertInto (out, clampRegion (r, limits));
    return finish (out, limits);
}

Regions resized (const Regions& rs, const Limits& limits, std::int32_t regionTick, std::int32_t newStart, std::int32_t newEnd)
{
    auto out = rs;
    const int idx = regionAt (out, regionTick);
    if (idx < 0)
        return rs;
    auto r = out[(size_t) idx];
    out.erase (out.begin() + idx);
    const bool startMoved = newStart != r.start;
    newStart = juce::jlimit (0, juce::jmax (0, limits.size - 1), newStart);
    newEnd = juce::jlimit (newStart + 1, juce::jmax (newStart + 1, limits.size), newEnd);
    // Too long for the effect: the edge being dragged stops at the limit.
    const auto longest = limits.longest (r.effect);
    if (newEnd - newStart > longest)
    {
        if (startMoved && newEnd == r.end())
            newStart = newEnd - longest;
        else
            newEnd = newStart + longest;
    }
    r.continuation = r.continuation && newStart == 0; // dragging its end keeps it wrapping
    r.start = newStart;
    r.length = newEnd - newStart;
    insertInto (out, r);
    return finish (out, limits);
}

Regions removed (const Regions& rs, const Limits& limits, std::int32_t regionTick)
{
    auto out = rs;
    const int idx = regionAt (out, regionTick);
    if (idx < 0)
        return rs;
    out.erase (out.begin() + idx);
    return finish (out, limits);
}

Regions recoloured (const Regions& rs, const Limits& limits, std::int32_t regionTick, int effect)
{
    auto out = rs;
    const int idx = regionAt (out, regionTick);
    if (idx < 0 || ! isEffect (effect))
        return rs;
    auto& r = out[(size_t) idx];
    r.effect = (std::int8_t) effect;
    r.continuation = false;
    r.length = juce::jmin (r.length, juce::jmax (1, limits.longest (effect))); // the new effect's limit
    return finish (out, limits);
}

std::int32_t snapDown (double tick, int snapTicks, int barTicks)
{
    const double bar = barTicks > 0 ? std::floor (tick / barTicks) * barTicks : 0.0;
    return (std::int32_t) (bar + std::floor ((tick - bar) / snapTicks) * snapTicks);
}

std::int32_t snapNearest (double tick, int snapTicks, int barTicks)
{
    const double bar = barTicks > 0 ? std::floor (tick / barTicks) * barTicks : 0.0;
    double line = bar + std::round ((tick - bar) / snapTicks) * snapTicks;
    if (barTicks > 0 && (line > bar + barTicks || std::abs (bar + barTicks - tick) < std::abs (line - tick)))
        line = bar + barTicks; // the next bar line is a grid line too
    return (std::int32_t) line;
}

juce::String lengthLabel (std::int32_t ticks, double bpm, int sixteenthsPerBar)
{
    // Whole bars, then the rest as a fraction of a whole note (16 16ths), reduced: 720 ticks = 3/16.
    const int barTicks = juce::jmax (1, sixteenthsPerBar) * glitch::ticksPerSixteenth;
    const int whole = 16 * glitch::ticksPerSixteenth;
    const int wholes = ticks / barTicks;
    int num = ticks % barTicks, den = whole;
    juce::String music;
    if (num > 0)
    {
        int a = num, b = den;
        while (b != 0)
        {
            const int t = a % b;
            a = b;
            b = t;
        }
        num /= a;
        den /= a;
        music = juce::String (num) + "/" + juce::String (den);
    }
    if (wholes > 0)
        music = juce::String (wholes) + (wholes == 1 ? " bar" : " bars") + (music.isNotEmpty() ? " + " + music : juce::String());
    const double ms = (double) ticks / glitch::ticksPerSixteenth * 15000.0 / juce::jmax (1.0, bpm);
    const auto time = ms >= 1000.0 ? juce::String (ms / 1000.0, 2) + " s" : juce::String ((int) std::lround (ms)) + " ms";
    // A length placed with snap Off is rarely a note value ("437/3840"): show just the time.
    if (num > 0 && den > 96)
        return time;
    return music + juce::String::fromUTF8 (" \xc2\xb7 ") + time;
}
} // namespace timeline

// ---------------------------------------------------------------------------
// GlitchTimeline
// ---------------------------------------------------------------------------
namespace
{
const char* shortEffectName (int effectIndex)
{
    static const char* names[] = { "DRY", "TAPE", "MOD", "RTRG", "SHFL",
                                   "REV", "CRSH", "GATE", "DLY", "STR" };
    return (effectIndex >= 0 && effectIndex <= 9) ? names[effectIndex] : "?";
}

constexpr float paletteH = 30.0f, rulerY = 38.0f, rulerH = 20.0f, regionHeaderH = 18.0f;
constexpr float overviewH = 12.0f, overviewGap = 5.0f;
constexpr float nowW = 150.0f, snapW = 62.0f, meterW = 62.0f, chipGap = 5.0f;
constexpr int binsPerCell = OpenGlitchAudioProcessor::scopeBinsPerStep;
constexpr int T = glitch::ticksPerSixteenth;
const juce::Colour limitColour { 0xffff5252 }; // past the song-mode limit, and length limits
} // namespace

GlitchTimeline::GlitchTimeline (OpenGlitchAudioProcessor& proc)
    : processor (proc)
{
    auto& state = proc.apvts;
    swingRaw = state.getRawParameterValue ("seq_swing");
    if (auto* lengthParam = state.getParameter ("seq_length"))
    {
        lengthAttachment = std::make_unique<juce::ParameterAttachment> (
            *lengthParam,
            [this] (float v)
            {
                patternLength = juce::jlimit (1, OpenGlitchAudioProcessor::maxLoopSteps, (int) std::lround (v));
                repaint();
            });
        lengthAttachment->sendInitialUpdate();
    }

    syncFromProcessor();
    zoomBars = proc.getTimelineZoom();
    follow = proc.getTimelineFollow();
    scrollBar = proc.getTimelineScroll();
    songBars = proc.getSongBars();
    snap = proc.getTimelineSnap();
    meter = proc.getMeter();
    barLen = meter.sixteenthsPerBar();
    beatLen = meter.sixteenthsPerBeat();

    if (auto* modeParam = state.getParameter ("seq_mode"))
    {
        modeAttachment = std::make_unique<juce::ParameterAttachment> (
            *modeParam,
            [this] (float v)
            {
                songMode = v >= 0.5f;
                selectedStart = -1;
                repaint();
            });
        modeAttachment->sendInitialUpdate();
    }

    setWantsKeyboardFocus (true);
    setMouseClickGrabsKeyboardFocus (true);
}

void GlitchTimeline::syncFromProcessor()
{
    const int version = processor.getRegionsVersion();
    if (version == syncedVersion)
        return;
    songRegions = processor.getSongRegions();
    loopRegions = processor.getLoopRegions();
    syncedVersion = version;
    repaint();
}

void GlitchTimeline::setSnap (glitch::Snap newSnap)
{
    snap = newSnap;
    processor.setTimelineSnap (newSnap);
    repaint();
}

// --- view ------------------------------------------------------------------
int GlitchTimeline::viewStart() const noexcept
{
    return songMode ? scrollBar * barLen : 0;
}

int GlitchTimeline::viewCells() const noexcept
{
    if (songMode)
        return zoomBars * barLen;
    return (patternLength + barLen - 1) / barLen * barLen; // Loop mode zooms to fit the pattern, in whole bars
}

int GlitchTimeline::contentEnd() const noexcept
{
    return songMode ? songBars * barLen : patternLength;
}

std::int32_t GlitchTimeline::wrapLength() const noexcept
{
    return songMode ? 0 : patternLength * T;
}

timeline::Limits GlitchTimeline::limits() const
{
    timeline::Limits l;
    l.size = songMode ? OpenGlitchAudioProcessor::songTickLimit : OpenGlitchAudioProcessor::loopTickLimit;
    l.wrapLength = wrapLength();
    for (int fx = 1; fx <= 9; ++fx)
        l.maxLength[(size_t) fx] = processor.getMaxRegionTicks (fx);
    return l;
}

long long GlitchTimeline::songIndexOf (int cell) const noexcept
{
    return songMode ? (long long) cell : cycleStart + cell;
}

// Swing follows the song's 16ths (in Loop mode, this pass's), so the cell
// is shifted to its song position, swung there, and shifted back.
double GlitchTimeline::swungCell (double cell) const noexcept
{
    if (swing <= 0.0)
        return cell;
    const double base = (double) songIndexOf (0);
    return glitch::swungPosition (base + cell, swing) - base;
}

double GlitchTimeline::unswungCell (double cell) const noexcept
{
    if (swing <= 0.0)
        return cell;
    const double base = (double) songIndexOf (0);
    return glitch::unswungPosition (base + cell, swing) - base;
}

void GlitchTimeline::scrollToBar (int bar)
{
    const int maxStart = juce::jmax (0, songBars - zoomBars);
    const int clamped = juce::jlimit (0, maxStart, bar);
    if (clamped != scrollBar)
    {
        scrollBar = clamped;
        processor.setTimelineScroll (scrollBar);
        repaint();
    }
}

void GlitchTimeline::scrollBy (int bars)
{
    if (songMode && bars != 0)
        userScroll (scrollBar + bars);
}

void GlitchTimeline::userScroll (int bar)
{
    if (follow)
    {
        follow = false; // taking the wheel stops the view chasing the playhead
        processor.setTimelineFollow (false);
    }
    scrollToBar (bar);
}

// --- layout ----------------------------------------------------------------
juce::Rectangle<float> GlitchTimeline::paletteBounds() const
{
    return { 0.0f, 0.0f, (float) getWidth(), paletteH };
}

juce::Rectangle<float> GlitchTimeline::chipBounds (int effect) const
{
    const float chipW = ((float) getWidth() - nowW - snapW - meterW - 10.0f * chipGap) / 9.0f;
    return { (float) (effect - 1) * (chipW + chipGap), 2.0f, chipW, paletteH - 4.0f };
}

juce::Rectangle<float> GlitchTimeline::snapBounds() const
{
    return { (float) getWidth() - nowW - snapW, 2.0f, snapW, paletteH - 4.0f };
}

juce::Rectangle<float> GlitchTimeline::meterBounds() const
{
    return { (float) getWidth() - nowW - snapW - meterW, 2.0f, meterW, paletteH - 4.0f };
}

juce::Rectangle<float> GlitchTimeline::rulerBounds() const
{
    return { 0.0f, rulerY, (float) getWidth(), rulerH };
}

juce::Rectangle<float> GlitchTimeline::laneBounds() const
{
    float bottom = (float) getHeight();
    if (songMode)
        bottom -= overviewH + overviewGap;
    return { 0.0f, rulerY + rulerH, (float) getWidth(), bottom - rulerY - rulerH };
}

juce::Rectangle<float> GlitchTimeline::overviewBounds() const
{
    return { 0.0f, (float) getHeight() - overviewH, (float) getWidth(), overviewH };
}

float GlitchTimeline::cellX (double cell) const
{
    const auto lane = laneBounds();
    return lane.getX() + (float) ((cell - viewStart()) * (double) lane.getWidth() / viewCells());
}

float GlitchTimeline::tickX (double tick) const
{
    return cellX (swungCell (tick / T));
}

double GlitchTimeline::tickAt (float x) const
{
    const auto lane = laneBounds();
    const double cell = viewStart() + juce::jlimit (0.0, (double) viewCells(),
                                                    (double) (x - lane.getX()) * viewCells() / lane.getWidth());
    return unswungCell (cell) * T;
}

std::int32_t GlitchTimeline::unitAt (float x) const
{
    const auto first = viewStart() * T, end = (viewStart() + viewCells()) * T;
    const double tick = juce::jlimit ((double) first, (double) juce::jmax (first, end - 1), tickAt (x));
    return juce::jmax (first, timeline::snapDown (tick, snapSize(), barLen * T));
}

std::int32_t GlitchTimeline::boundaryAt (float x) const
{
    const auto first = viewStart() * T, last = (viewStart() + viewCells()) * T;
    return juce::jlimit (first, last, timeline::snapNearest (tickAt (x), snapSize(), barLen * T));
}

int GlitchTimeline::effectChipAt (juce::Point<float> p) const
{
    for (int fx = 1; fx <= 9; ++fx)
        if (chipBounds (fx).contains (p))
            return fx;
    return 0;
}

int GlitchTimeline::regionIndexAt (juce::Point<float> p, Edge& edge) const
{
    edge = Edge::none;
    const auto lane = laneBounds();
    if (! lane.contains (p))
        return -1;
    const auto& rs = currentRegions();
    const int idx = timeline::regionAt (rs, (std::int64_t) std::floor (tickAt (p.x)));
    if (idx < 0)
        return -1;

    const auto& r = rs[(size_t) idx];
    const float x0 = tickX (r.start), x1 = tickX (r.end());
    const float grip = juce::jmin (7.0f, (x1 - x0) * 0.25f);
    // Only edges that are on screen can be grabbed.
    if (x0 >= lane.getX() && p.x < x0 + grip)
        edge = Edge::start;
    else if (x1 <= lane.getRight() && p.x >= x1 - grip)
        edge = Edge::end;
    return idx;
}

// --- edits -----------------------------------------------------------------
void GlitchTimeline::commit (const timeline::Regions& next)
{
    if (next == currentRegions())
        return;
    if (songMode)
    {
        processor.setSongRegions (next);
        songRegions = processor.getSongRegions();
    }
    else
    {
        processor.setLoopRegions (next);
        loopRegions = processor.getLoopRegions();
    }
    syncedVersion = processor.getRegionsVersion();
    repaint();
}

void GlitchTimeline::selectEffect (int effect)
{
    if (effect < 1 || effect > 9)
        return;
    brush = effect;
    if (onEffectTouched)
        onEffectTouched (effect);
    repaint();
}

void GlitchTimeline::dropEffect (int effect, int tick)
{
    // Onto a region: recolour it. Onto empty lane: the grid cell there.
    const auto& rs = currentRegions();
    if (const int hit = timeline::regionAt (rs, tick); hit >= 0)
        commit (timeline::recoloured (rs, limits(), rs[(size_t) hit].start, effect));
    else
        commit (timeline::inserted (rs, limits(), { timeline::snapDown (tick, snapSize(), barLen * T), newRegionLength(), (std::int8_t) effect, false }));
    const int idx = timeline::regionAt (currentRegions(), tick);
    selectedStart = idx >= 0 ? currentRegions()[(size_t) idx].start : -1;
}

void GlitchTimeline::drawRegion (int effect, int fromTick, int toTick)
{
    commit (timeline::drawn (currentRegions(), limits(), effect, fromTick, toTick));
    selectedStart = juce::jmin (fromTick, toTick);
}

std::int32_t GlitchTimeline::moveLimit (std::int32_t length) const noexcept
{
    // A loop region stays inside the bars on screen (steps past them are
    // hidden and never play); a song region may run on past the window.
    const auto end = songMode ? OpenGlitchAudioProcessor::songTickLimit : (viewStart() + viewCells()) * T;
    return juce::jmax (0, end - length);
}

void GlitchTimeline::moveRegion (int regionTick, int newStart)
{
    const auto& rs = currentRegions();
    const int idx = timeline::regionAt (rs, regionTick);
    if (idx < 0)
        return;
    const auto start = juce::jlimit (0, moveLimit (rs[(size_t) idx].length), newStart);
    commit (timeline::moved (rs, limits(), regionTick, start));
    selectedStart = start;
}

void GlitchTimeline::resizeRegion (int regionTick, int newStart, int newEnd)
{
    commit (timeline::resized (currentRegions(), limits(), regionTick, newStart, newEnd));
    const int idx = timeline::regionAt (currentRegions(), juce::jmax (0, newEnd - 1));
    selectedStart = idx >= 0 ? currentRegions()[(size_t) idx].start : -1;
}

void GlitchTimeline::removeRegion (int regionTick)
{
    commit (timeline::removed (currentRegions(), limits(), regionTick));
    selectedStart = -1;
}

void GlitchTimeline::recolourRegion (int regionTick, int effect)
{
    commit (timeline::recoloured (currentRegions(), limits(), regionTick, effect));
}

void GlitchTimeline::clearAll()
{
    if (songMode)
    {
        processor.clearSongBars (scrollBar, zoomBars);
        syncFromProcessor();
    }
    else
    {
        commit ({});
    }
    selectedStart = -1;
}

void GlitchTimeline::diceVisible (bool fill)
{
    if (! songMode)
        return;
    processor.randomizeSongBars (scrollBar, zoomBars, fill);
    syncFromProcessor();
}

void GlitchTimeline::showRegionMenu (int regionTick)
{
    const int idx = timeline::regionAt (currentRegions(), regionTick);
    if (idx < 0)
        return;
    const auto region = currentRegions()[(size_t) idx];

    juce::PopupMenu menu;
    menu.addSectionHeader ("Change effect");
    for (int fx = 1; fx <= 9; ++fx)
        menu.addColouredItem (fx, glitch::effectName (fx), glitch::effectColour (fx), true,
                              fx == region.effect);
    menu.addSeparator();
    menu.addItem (100, "Remove");

    juce::Component::SafePointer<GlitchTimeline> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                        [safe, start = region.start] (int result)
                        {
                            if (safe == nullptr || result == 0)
                                return;
                            if (result == 100)
                                safe->removeRegion (start);
                            else
                            {
                                safe->recolourRegion (start, result);
                                safe->selectEffect (result);
                            }
                        });
}

void GlitchTimeline::showSnapMenu()
{
    juce::PopupMenu menu;
    using glitch::Snap;
    menu.addSectionHeader ("Snap edits to");
    auto item = [&] (Snap s, const char* label) { menu.addItem ((int) s + 1, label, true, snap == s); };
    item (Snap::quarter, "1/4 notes");
    item (Snap::eighth, "1/8 notes");
    item (Snap::eighthTriplet, "1/8 triplets");
    item (Snap::sixteenth, "1/16 notes");
    item (Snap::sixteenthTriplet, "1/16 triplets");
    item (Snap::thirtySecond, "1/32 notes");
    menu.addSeparator();
    item (Snap::off, "Off (place freely)");
    juce::Component::SafePointer<GlitchTimeline> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (
                            localAreaToGlobal (snapBounds().toNearestInt())),
                        [safe] (int result)
                        {
                            if (safe != nullptr && result > 0)
                                safe->setSnap ((glitch::Snap) (result - 1));
                        });
}

void GlitchTimeline::showMeterMenu()
{
    // The DAW's meter wins when it reports one; this list sets the one used otherwise.
    static const glitch::Meter choices[] = { { 2, 4 }, { 3, 4 }, { 4, 4 }, { 5, 4 }, { 6, 4 }, { 7, 4 },
                                             { 3, 8 }, { 5, 8 }, { 6, 8 }, { 7, 8 }, { 9, 8 }, { 12, 8 },
                                             { 2, 2 }, { 3, 2 } };
    const auto manual = processor.getManualMeter();
    juce::PopupMenu menu;
    if (processor.isMeterFromHost())
    {
        menu.addSectionHeader ("Following the DAW: " + meter.toString());
        menu.addSectionHeader ("When the DAW reports none, use");
    }
    else
    {
        menu.addSectionHeader ("Meter (the DAW reports none)");
    }
    int id = 1;
    for (const auto& m : choices)
    {
        if (id == 7 || id == 13)
            menu.addSeparator();
        menu.addItem (id++, m.toString(), true, m == manual);
    }
    juce::Component::SafePointer<GlitchTimeline> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (
                            localAreaToGlobal (meterBounds().toNearestInt())),
                        [safe] (int result)
                        {
                            if (safe == nullptr || result <= 0)
                                return;
                            safe->processor.setManualMeter (choices[result - 1]);
                            safe->refresh();
                        });
}

// --- mouse -----------------------------------------------------------------
GlitchTimeline::~GlitchTimeline()
{
    endUndoGesture();
}

void GlitchTimeline::endUndoGesture()
{
    if (undoGestureOpen)
    {
        undoGestureOpen = false;
        processor.endUndoGesture();
    }
}

void GlitchTimeline::mouseDown (const juce::MouseEvent& e)
{
    lastMouseActivityMs = juce::Time::getMillisecondCounter();
    mousePos = e.position;
    drag = Drag::none;
    endUndoGesture(); // a drag whose mouse-up never arrived

    if (const int chip = effectChipAt (e.position); chip > 0)
    {
        selectEffect (chip);
        drag = Drag::chip;
        chipDragEffect = chip;
        return;
    }

    if (snapBounds().contains (e.position))
    {
        showSnapMenu();
        return;
    }

    if (meterBounds().contains (e.position))
    {
        showMeterMenu();
        return;
    }

    if (songMode && overviewBounds().contains (e.position))
    {
        drag = Drag::overview;
        mouseDrag (e);
        return;
    }

    if (! laneBounds().contains (e.position))
        return;

    Edge edge = Edge::none;
    const int idx = regionIndexAt (e.position, edge);
    const auto unit = unitAt (e.position.x);
    const auto& rs = currentRegions();

    if (e.mods.isPopupMenu())
    {
        if (idx >= 0)
        {
            selectedStart = rs[(size_t) idx].start;
            showRegionMenu (selectedStart);
        }
        else
        {
            juce::PopupMenu menu;
            menu.addSectionHeader ("Add at " + positionLabel (songIndexOf (unit / T), true));
            for (int fx = 1; fx <= 9; ++fx)
                menu.addColouredItem (fx, glitch::effectName (fx), glitch::effectColour (fx));
            juce::Component::SafePointer<GlitchTimeline> safe (this);
            menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                                [safe, unit] (int fx)
                                {
                                    if (safe != nullptr && fx > 0)
                                    {
                                        safe->dropEffect (fx, unit);
                                        safe->selectEffect (fx);
                                    }
                                });
        }
        repaint();
        return;
    }

    // Everything from here to mouse-up is one undo step.
    processor.beginUndoGesture();
    undoGestureOpen = true;
    dragOrigin = rs;
    if (idx >= 0)
    {
        const auto& r = rs[(size_t) idx];
        selectedStart = r.start;
        dragRegionStart = r.start;
        dragRegionEnd = r.end();
        dragGrabTick = tickAt (e.position.x);
        selectEffect (r.effect); // the knobs and the draw colour follow the pick
        if (edge == Edge::start)
            drag = Drag::resizeStart;
        else if (edge == Edge::end)
            drag = Drag::resizeEnd;
        else
            drag = Drag::move;
    }
    else
    {
        drag = Drag::draw;
        dragAnchor = unit;
        drawRegion (brush, unit, unit + newRegionLength());
        if (onEffectTouched)
            onEffectTouched (brush);
    }
    repaint();
}

void GlitchTimeline::mouseDrag (const juce::MouseEvent& e)
{
    lastMouseActivityMs = juce::Time::getMillisecondCounter();
    mousePos = e.position;
    const float x = e.position.x;
    const int unit = snapSize();

    switch (drag)
    {
        case Drag::draw:
        {
            const auto at = unitAt (x);
            const auto lo = juce::jmin (dragAnchor, at);
            const auto hi = juce::jmax (juce::jmax (dragAnchor, at) + unit, lo + newRegionLength());
            commit (timeline::drawn (dragOrigin, limits(), brush, lo, hi));
            selectedStart = lo;
            break;
        }
        case Drag::move:
        {
            const auto length = dragRegionEnd - dragRegionStart;
            const auto wanted = timeline::snapNearest (dragRegionStart + (tickAt (x) - dragGrabTick), unit, barLen * T);
            const auto newStart = juce::jlimit (0, moveLimit (length), wanted);
            commit (timeline::moved (dragOrigin, limits(), dragRegionStart, newStart));
            selectedStart = newStart;
            break;
        }
        case Drag::resizeStart:
        {
            const auto newStart = juce::jmin (boundaryAt (x), dragRegionEnd - shortestResize());
            commit (timeline::resized (dragOrigin, limits(), dragRegionStart, juce::jmax (0, newStart), dragRegionEnd));
            const int idx = timeline::regionAt (currentRegions(), dragRegionEnd - 1);
            selectedStart = idx >= 0 ? currentRegions()[(size_t) idx].start : -1;
            break;
        }
        case Drag::resizeEnd:
        {
            const auto newEnd = juce::jmax (boundaryAt (x), dragRegionStart + shortestResize());
            commit (timeline::resized (dragOrigin, limits(), dragRegionStart, dragRegionStart, newEnd));
            break;
        }
        case Drag::overview:
        {
            // Centre the window on the bar under the pointer.
            const auto ov = overviewBounds();
            const float frac = juce::jlimit (0.0f, 1.0f, (x - ov.getX()) / ov.getWidth());
            userScroll ((int) std::floor (frac * (float) songBars) - zoomBars / 2);
            break;
        }
        case Drag::chip:
        case Drag::none:
            break;
    }
    repaint();
}

void GlitchTimeline::mouseUp (const juce::MouseEvent& e)
{
    lastMouseActivityMs = juce::Time::getMillisecondCounter();
    if (drag == Drag::chip && laneBounds().contains (e.position))
        dropEffect (chipDragEffect, (int) std::floor (tickAt (e.position.x)));
    drag = Drag::none;
    endUndoGesture();
    repaint();
}

void GlitchTimeline::mouseDoubleClick (const juce::MouseEvent& e)
{
    Edge edge = Edge::none;
    if (const int idx = regionIndexAt (e.position, edge); idx >= 0 && ! e.mods.isPopupMenu())
        removeRegion (currentRegions()[(size_t) idx].start);
}

void GlitchTimeline::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (! songMode)
    {
        Component::mouseWheelMove (e, wheel);
        return;
    }
    // Wheel or trackpad, either axis: positive moves later in the song.
    const float delta = std::abs (wheel.deltaX) > std::abs (wheel.deltaY) ? -wheel.deltaX : -wheel.deltaY;
    wheelAccum += delta;
    constexpr float perBar = 0.12f;
    int bars = 0;
    while (wheelAccum >= perBar)
    {
        wheelAccum -= perBar;
        ++bars;
    }
    while (wheelAccum <= -perBar)
    {
        wheelAccum += perBar;
        --bars;
    }
    if (bars != 0)
        userScroll (scrollBar + bars);
}

void GlitchTimeline::mouseMove (const juce::MouseEvent& e)
{
    if (e.position.getDistanceFrom (mousePos) > 2.0f)
        lastMouseActivityMs = juce::Time::getMillisecondCounter();
    mousePos = e.position;
    mouseInside = true;

    Edge edge = Edge::none;
    const int idx = regionIndexAt (e.position, edge);
    if (effectChipAt (e.position) > 0)
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    else if (snapBounds().contains (e.position) || meterBounds().contains (e.position) || (songMode && overviewBounds().contains (e.position)))
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    else if (idx >= 0 && edge != Edge::none)
        setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
    else if (idx >= 0)
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    else if (laneBounds().contains (e.position))
        setMouseCursor (juce::MouseCursor::CrosshairCursor);
    else
        setMouseCursor (juce::MouseCursor::NormalCursor);
    repaint();
}

void GlitchTimeline::mouseExit (const juce::MouseEvent&)
{
    mouseInside = false;
    repaint();
}

bool GlitchTimeline::keyPressed (const juce::KeyPress& key)
{
    if (selectedStart < 0 || timeline::regionAt (currentRegions(), selectedStart) < 0)
        return false;
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
    {
        removeRegion (selectedStart);
        return true;
    }
    if (key == juce::KeyPress::leftKey || key == juce::KeyPress::rightKey)
    {
        moveRegion (selectedStart, selectedStart + (key == juce::KeyPress::leftKey ? -nudgeStep() : nudgeStep()));
        return true;
    }
    return false;
}

juce::String GlitchTimeline::getTooltip()
{
    if (juce::Time::getMillisecondCounter() - lastMouseActivityMs < tipHoldOffMs || drag != Drag::none)
        return {};

    const auto pos = getMouseXYRelative().toFloat();
    if (const int chip = effectChipAt (pos); chip > 0)
    {
        auto tip = juce::String (glitch::effectName (chip)) + ": " + glitch::effectBlurb (chip)
                   + "\n\nDrag it onto the timeline to drop it on the grid (dropping it on a "
                     "region recolours that region). Or click to select it, then click-drag "
                     "on the timeline to draw it.";
        if (const auto most = processor.getMaxRegionTicks (chip); most > 0)
            tip << "\n\nIt plays back recent audio, so a region of it can last up to "
                << timeline::lengthLabel (most, processor.getDisplayBpm()).fromLastOccurrenceOf (juce::String::fromUTF8 ("\xc2\xb7 "), false, false)
                << " at this tempo.";
        return tip;
    }

    if (snapBounds().contains (pos))
        return "Snap: the grid every edit lands on, counted from each bar line. 1/4, 1/8, 1/8 triplets, "
               "1/16, 1/16 triplets, 1/32, or Off to place starts and ends anywhere (the arrow keys "
               "then nudge by 1/64).";

    if (meterBounds().contains (pos))
        return processor.isMeterFromHost()
                   ? "Meter: " + meter.toString() + ", from the DAW. Bars, beats and the bar LFO rates "
                     "follow it. Click to set the meter used when the DAW doesn't report one."
                   : "Meter: " + meter.toString() + " for bars, beats and the bar LFO rates. The DAW "
                     "isn't reporting one, so this setting is used (saved with the session).";

    if (songMode && overviewBounds().contains (pos))
        return "The whole song. Click or drag to jump there; the box is what's on screen.";

    if (rulerBounds().contains (pos))
        return songMode ? juce::String ("Song position (bar.beat), with the time at each bar at this "
                                        "tempo. Scroll with the wheel or the strip below, or turn on FOLLOW.")
                        : juce::String ("Song position (bar.beat) of the current pass through the "
                                        "pattern loop, with the time at each bar. The pattern repeats "
                                        "every Length steps.");

    Edge edge = Edge::none;
    if (const int idx = regionIndexAt (pos, edge); idx >= 0)
    {
        const auto& r = currentRegions()[(size_t) idx];
        auto tip = juce::String (glitch::effectName (r.effect)) + ", "
                   + positionLabel (songIndexOf (r.start / T), true) + ", "
                   + timeline::lengthLabel (r.length, processor.getDisplayBpm(), barLen)
                   + ": " + glitch::effectBlurb (r.effect);
        if (r.continuation)
            tip << "\n\nThis carries on the region that wraps around from the end of the loop.";
        return tip + "\n\nDrag to move it, drag its edges to resize. Double-click or Delete "
                     "removes it; right-click to change the effect.";
    }

    if (isPastSongLimit() && laneBounds().contains (pos))
        return "The playhead is past bar " + juce::String (processor.getMaxSongBars())
               + ", the furthest Song mode can hold, so the plugin passes audio through dry. "
                 "Switch to LOOP to keep glitching past it.";

    if (laneBounds().contains (pos))
        return juce::String (songMode ? "Song mode: effects play once, right where you put them. "
                                      : "")
               + "Empty timeline plays dry. Click-drag to draw " + glitch::effectName (brush)
               + ", drag any effect chip here, or right-click to pick one.";
    return {};
}

// --- playback state ----------------------------------------------------------
void GlitchTimeline::refresh()
{
    if (drag == Drag::none)
        syncFromProcessor(); // DICE, CLEAR, templates, pattern switches, session loads

    // View settings can change from the sequencer bar.
    zoomBars = processor.getTimelineZoom();
    songBars = processor.getSongBars();
    meter = processor.getMeter();
    barLen = meter.sixteenthsPerBar();
    beatLen = meter.sixteenthsPerBeat();
    if (const bool f = processor.getTimelineFollow(); f != follow)
        follow = f;
    swing = swingRaw != nullptr ? (double) swingRaw->load() : 0.0;

    const int step = processor.getCurrentStep();
    if (step != playStep)
    {
        playStep = step;
        const int idx = step >= 0 ? timeline::regionAt (currentRegions(), (std::int64_t) step * T) : -1;
        if (idx >= 0 && currentRegions()[(size_t) idx].start == step * T && ! currentRegions()[(size_t) idx].continuation)
        {
            flashTick = step * T; // a fresh trigger flares its region
            flashAmount = 1.0f;
        }
    }
    flashAmount = flashAmount > 0.02f ? flashAmount * 0.8f : 0.0f;

    songPos = processor.getSongSixteenth();
    if (songPos >= 0.0)
    {
        const auto g16 = (long long) std::floor (songPos);
        cycleStart = g16 - (g16 % patternLength);
    }
    else
    {
        cycleStart = 0; // stopped: label the loop from the top
    }

    if (songMode && songPos >= 0.0)
    {
        const int playBar = (int) (songPos / barLen);
        // Hosts don't report a project's length: the song grows as playback passes its end.
        if (playBar >= songBars && playBar < processor.getMaxSongBars())
        {
            songBars = playBar + 1;
            processor.setSongBars (songBars);
        }
        // Follow pages the view along with the playhead.
        if (follow && (playBar < scrollBar || playBar >= scrollBar + zoomBars))
            scrollToBar (playBar / zoomBars * zoomBars);
    }
    scrollToBar (scrollBar); // re-clamp after zoom / length changes
    repaint(); // the waveform is live
}

juce::String GlitchTimeline::positionLabel (long long sixteenth, bool withSixteenth) const
{
    const auto bar = sixteenth / barLen + 1;
    const auto inBar = sixteenth % barLen;
    auto s = juce::String (bar) + "." + juce::String (inBar / beatLen + 1);
    if (withSixteenth)
        s << "." << juce::String (inBar % beatLen + 1);
    return s;
}

// --- painting ----------------------------------------------------------------
void GlitchTimeline::paint (juce::Graphics& g)
{
    // The playhead in 16ths, as heard: within the loop in Loop mode, the song 16th in Song mode.
    double playCell = -1.0;
    if (songPos >= 0.0)
        playCell = songMode ? songPos : std::fmod (songPos, (double) patternLength);

    paintPalette (g);
    paintRuler (g, playCell);
    paintLane (g, playCell);
    if (songMode)
        paintOverview (g);
}

void GlitchTimeline::paintPalette (juce::Graphics& g)
{
    using namespace glitch::palette;
    const bool draggingChip = drag == Drag::chip;

    for (int fx = 1; fx <= 9; ++fx)
    {
        const auto r = chipBounds (fx);
        const auto colour = glitch::effectColour (fx);
        const bool selected = fx == brush;
        const bool hover = mouseInside && r.contains (mousePos) && ! draggingChip;

        g.setColour (selected ? colour : colour.withAlpha (hover ? 0.28f : 0.14f));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (colour.withAlpha (selected ? 1.0f : 0.65f));
        g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
        g.setColour (selected ? cellStroke : text.interpolatedWith (colour, 0.45f));
        g.setFont (juce::Font (juce::FontOptions (11.5f)).boldened());
        g.drawFittedText (juce::String (glitch::effectName (fx)).toUpperCase(),
                          r.reduced (3.0f, 0.0f).toNearestInt(), juce::Justification::centred, 1, 0.8f);
    }

    // METER and SNAP: small pickers with a caption over the value.
    auto picker = [&] (juce::Rectangle<float> bounds, const char* caption, const juce::String& value, const char* tag)
    {
        const auto r = bounds.withTrimmedLeft (chipGap);
        const bool hover = mouseInside && r.contains (mousePos);
        g.setColour (hover ? cellOff.brighter (0.15f) : cellOff);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (cellStroke.brighter (0.4f));
        g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
        auto inner = r.reduced (6.0f, 0.0f);
        auto top = inner.removeFromTop (inner.getHeight() * 0.45f).translated (0.0f, 2.0f);
        g.setFont (juce::Font (juce::FontOptions (10.0f)).boldened());
        g.setColour (textDim);
        g.drawText (caption, top, juce::Justification::centredLeft);
        if (tag != nullptr) // e.g. DAW: where the value comes from
        {
            g.setColour (lcd.withAlpha (0.8f));
            g.drawText (tag, top, juce::Justification::centredRight);
        }
        g.setFont (juce::Font (juce::FontOptions (12.0f)).boldened());
        g.setColour (text);
        g.drawText (value, inner.translated (0.0f, -1.0f), juce::Justification::centredLeft);
        juce::Path caret;
        const float cx = r.getRight() - 9.0f, cy = r.getCentreY() + 4.0f;
        caret.addTriangle (cx - 3.5f, cy - 1.5f, cx + 3.5f, cy - 1.5f, cx, cy + 2.5f);
        g.setColour (textDim);
        g.fillPath (caret);
    };
    picker (meterBounds(), "METER", meter.toString(), processor.isMeterFromHost() ? "DAW" : nullptr);
    picker (snapBounds(), "SNAP", glitch::snapName (snap), nullptr);

    // NOW readout: the effect sounding this instant, and where in the song.
    const auto box = juce::Rectangle<float> ((float) getWidth() - nowW + 6.0f, 2.0f, nowW - 6.0f, paletteH - 4.0f);
    g.setColour (juce::Colour (0xff0d1f16));
    g.fillRoundedRectangle (box, 4.0f);
    g.setColour (lcd.withAlpha (0.25f));
    g.drawRoundedRectangle (box, 4.0f, 1.0f);

    auto inner = box.reduced (8.0f, 0.0f);
    g.setFont (juce::Font (juce::FontOptions (11.0f)).boldened());
    g.setColour (lcd.withAlpha (0.6f));
    g.drawText ("NOW", inner.removeFromLeft (30.0f), juce::Justification::centredLeft);

    if (songPos < 0.0 || playStep < 0)
    {
        g.setColour (textDim);
        g.drawText ("STOPPED", inner, juce::Justification::centredLeft);
        return;
    }
    if (isPastSongLimit())
    {
        g.setFont (juce::Font (juce::FontOptions (11.5f)).boldened());
        g.setColour (limitColour);
        g.drawText ("PAST LIMIT", inner, juce::Justification::centredLeft);
    }
    else
    {
        const double here = songMode ? songPos : std::fmod (songPos, (double) patternLength);
        const auto& rs = currentRegions();
        const int idx = timeline::regionAt (rs, (std::int64_t) std::floor (unswungCell (here) * T));
        const int fx = idx >= 0 ? (int) rs[(size_t) idx].effect : 0;
        g.setFont (juce::Font (juce::FontOptions (12.5f)).boldened());
        g.setColour (fx > 0 ? glitch::effectColour (fx) : text.withAlpha (0.7f));
        g.drawText (juce::String (glitch::effectName (fx)).toUpperCase(), inner, juce::Justification::centredLeft);
    }
    g.setColour (lcd);
    g.setFont (juce::Font (juce::FontOptions (11.5f)));
    g.drawText (positionLabel ((long long) std::floor (songPos), true), inner, juce::Justification::centredRight);
}

void GlitchTimeline::paintRuler (juce::Graphics& g, double playCell)
{
    using namespace glitch::palette;
    const auto ruler = rulerBounds();
    g.setColour (juce::Colour (0xff1a1e24));
    g.fillRoundedRectangle (ruler, 3.0f);

    const double bpm = juce::jmax (1.0, (double) processor.getDisplayBpm());
    auto timeLabel = [bpm] (long long sixteenth)
    {
        const double seconds = (double) sixteenth * 15.0 / bpm;
        const int minutes = (int) (seconds / 60.0);
        return juce::String (minutes) + ":" + juce::String (seconds - minutes * 60.0, 1).paddedLeft ('0', 4);
    };

    const int first = viewStart(), count = viewCells();
    const float cellW = (float) (cellX (first + 1) - cellX (first));
    const float beatW = cellW * (float) beatLen;
    for (int i = 0; i <= count; ++i)
    {
        const int cell = first + i;
        const long long at = songIndexOf (cell);
        const float x = cellX (swungCell (cell)); // off-beat 16ths sound (and show) late
        const bool inPlay = cell < contentEnd();
        const bool bar = at % barLen == 0, beat = at % barLen % beatLen == 0;
        if (! beat && cellW < 40.0f)
            continue; // zoomed out, the 16th ticks are only noise
        const float h = bar ? ruler.getHeight() : beat ? ruler.getHeight() * 0.55f : ruler.getHeight() * 0.25f;
        g.setColour ((bar ? text : textDim).withAlpha (inPlay ? (bar ? 0.8f : 0.55f) : 0.2f));
        g.fillRect (x - 0.5f, ruler.getBottom() - h, 1.0f, h);

        if (beat && i < count && (bar || beatW >= 22.0f)) // crowded beats go unlabelled
        {
            const auto font = juce::Font (juce::FontOptions (bar ? 12.0f : 11.0f)).withStyle (
                bar ? juce::Font::bold : juce::Font::plain);
            const auto label = positionLabel (at, false);
            g.setFont (font);
            g.setColour ((bar ? text : textDim).withAlpha (inPlay ? 1.0f : 0.3f));
            // A bar label may use the whole beat, or the whole bar when its beats go unlabelled.
            const float room = bar && beatW < 22.0f ? cellW * (float) barLen : beatW;
            const auto area = juce::Rectangle<float> (x + 3.0f, ruler.getY(), room - 4.0f, ruler.getHeight() - 4.0f);
            g.drawText (label, area, juce::Justification::centredLeft);

            // The time at each bar, where there's room before the next label.
            if (bar)
            {
                const float used = juce::GlyphArrangement::getStringWidth (font, label) + 6.0f;
                const auto time = timeLabel (at);
                const auto timeFont = juce::Font (juce::FontOptions (10.5f));
                if (juce::GlyphArrangement::getStringWidth (timeFont, time) + used < area.getWidth())
                {
                    g.setFont (timeFont);
                    g.setColour (lcd.withAlpha (inPlay ? 0.55f : 0.2f));
                    g.drawText (time, area.withTrimmedLeft (used), juce::Justification::centredLeft);
                }
            }
        }
    }

    if (playCell >= first && playCell <= first + count)
    {
        const float x = cellX (playCell);
        juce::Path head;
        head.addTriangle (x - 5.0f, ruler.getY(), x + 5.0f, ruler.getY(), x, ruler.getY() + 7.0f);
        g.setColour (lamp);
        g.fillPath (head);
    }
}

void GlitchTimeline::paintLane (juce::Graphics& g, double playCell)
{
    using namespace glitch::palette;
    const auto lane = laneBounds();
    const int first = viewStart(), count = viewCells(), last = first + count; // [first, last), 16ths
    const std::int32_t firstTick = first * T, lastTick = last * T;
    const float cellW = lane.getWidth() / (float) count;
    const auto& rs = currentRegions();

    g.setColour (juce::Colour (0xff13161b));
    g.fillRoundedRectangle (lane, 4.0f);

    juce::Graphics::ScopedSaveState clip (g);
    g.reduceClipRegion (lane.toNearestInt());

    // Alternate beat bands so the grid reads in beats (edges swung, like the beat lines).
    for (int cell = first - (int) (songIndexOf (first) % barLen % beatLen); cell < last; cell += beatLen)
    {
        if ((songIndexOf (cell) % barLen / beatLen) % 2 == 1)
        {
            const float x0 = cellX (swungCell (cell)), x1 = cellX (swungCell (cell + beatLen));
            g.setColour (juce::Colours::white.withAlpha (0.025f));
            g.fillRect (x0, lane.getY(), x1 - x0, lane.getHeight());
        }
    }

    // Regions on screen.
    std::vector<size_t> visible;
    for (size_t i = 0; i < rs.size(); ++i)
        if (rs[i].end() > firstTick && rs[i].start < lastTick)
            visible.push_back (i);
    const int playIdx = playCell >= 0.0 ? timeline::regionAt (rs, (std::int64_t) std::floor (unswungCell (playCell) * T)) : -1;
    auto regionRect = [&] (const timeline::Region& r)
    {
        return juce::Rectangle<float> (tickX (r.start), lane.getY(), tickX (r.end()) - tickX (r.start),
                                       lane.getHeight()).reduced (1.0f);
    };
    auto flareOf = [&] (const timeline::Region& r)
    {
        return r.contains (flashTick) ? flashAmount : 0.0f;
    };

    // Region bodies sit behind the waveform.
    for (auto i : visible)
    {
        const auto& r = rs[i];
        g.setColour (glitch::effectColour (r.effect).withAlpha (
            0.12f + ((int) i == playIdx ? 0.12f : 0.0f) + 0.18f * flareOf (r)));
        g.fillRoundedRectangle (regionRect (r), 3.0f);
    }

    // Live waveform: input as a faint ghost, output on top in the colour of
    // whatever effect was sounding at that moment. Ahead of the playhead is
    // the previous pass, drawn dimmer.
    {
        const float top = lane.getY() + regionHeaderH + 4.0f;
        const float cy = (top + lane.getBottom() - 4.0f) * 0.5f;
        const float amp = (lane.getBottom() - 4.0f - top) * 0.5f;
        const float binW = cellW / (float) binsPerCell;
        const int drawEnd = juce::jmin (last, contentEnd()); // nothing recorded past it
        auto level = [&] (int bin, bool output)
        {
            return juce::jmin (1.0f, songMode ? processor.getSongScope (bin, output)
                                              : processor.getLoopScope (bin, output));
        };

        if (drawEnd > first)
        {
            const int binFirst = first * binsPerCell, binEnd = drawEnd * binsPerCell;
            auto binX = [&] (int bin) { return lane.getX() + (float) (bin - binFirst) * binW; };

            juce::Path ghost;
            ghost.startNewSubPath (binX (binFirst), cy);
            for (int b = binFirst; b < binEnd; ++b)
                ghost.lineTo (binX (b) + binW * 0.5f, cy - level (b, false) * amp);
            ghost.lineTo (binX (binEnd), cy);
            for (int b = binEnd - 1; b >= binFirst; --b)
                ghost.lineTo (binX (b) + binW * 0.5f, cy + level (b, false) * amp);
            ghost.closeSubPath();
            g.setColour (juce::Colours::white.withAlpha (0.09f));
            g.fillPath (ghost);

            for (int b = binFirst; b < binEnd; ++b)
            {
                const float v = level (b, true);
                if (v < 0.002f)
                    continue;
                // Bins are moments; regions are stored straight and sound swung.
                const double moment = ((double) b + 0.5) / binsPerCell;
                const int owner = timeline::regionAt (rs, (std::int64_t) std::floor (unswungCell (moment) * T));
                const int fx = owner >= 0 ? (int) rs[(size_t) owner].effect : 0;
                auto colour = fx > 0 ? glitch::effectColour (fx).brighter (0.2f) : text.withAlpha (0.65f);
                if (playCell >= 0.0 && moment > playCell)
                    colour = colour.withMultipliedAlpha (0.45f);
                g.setColour (colour);
                const float h = juce::jmax (0.8f, v * amp);
                g.fillRect (binX (b), cy - h, binW + 0.3f, h * 2.0f); // overlap: no seams
            }
        }

        g.setColour (juce::Colours::white.withAlpha (0.08f));
        g.fillRect (lane.getX(), cy - 0.5f, lane.getWidth(), 1.0f);
    }

    // Grid lines over everything: bars strongest, then beats, then 16ths, and
    // the snap grid lines that fall between 16ths (1/32, triplets) faintest
    // when there's room for them. The grid restarts at every bar line.
    const int unit = snapSize();
    if (unit != T && ! snapOff() && count <= 32)
    {
        g.setColour (juce::Colours::white.withAlpha (0.03f));
        const std::int32_t barTicks = barLen * T;
        for (auto bar = firstTick - firstTick % barTicks; bar < lastTick; bar += barTicks)
            for (auto t = bar + unit; t < bar + barTicks && t < lastTick; t += unit)
                if (t > firstTick && t % T != 0)
                    g.fillRect (tickX (t) - 0.5f, lane.getY() + regionHeaderH, 1.0f, lane.getHeight() - regionHeaderH);
    }
    for (int cell = first + 1; cell < last; ++cell)
    {
        const long long at = songIndexOf (cell);
        const bool barLine = at % barLen == 0, beatLine = at % barLen % beatLen == 0;
        const float alpha = barLine ? 0.28f : beatLine ? 0.15f : (cellW < 40.0f ? 0.0f : 0.05f);
        if (alpha <= 0.0f)
            continue;
        g.setColour (juce::Colours::white.withAlpha (alpha));
        g.fillRect (cellX (swungCell (cell)) - 0.5f, lane.getY() + regionHeaderH, barLine ? 1.5f : 1.0f,
                    lane.getHeight() - regionHeaderH);
    }

    // Region headers, outlines, grips.
    Edge hoverEdge = Edge::none;
    const int hoverIdx = mouseInside && drag == Drag::none ? regionIndexAt (mousePos, hoverEdge) : -1;
    for (auto i : visible)
    {
        const auto& r = rs[i];
        const auto colour = glitch::effectColour (r.effect);
        const auto body = regionRect (r);
        const bool playing = (int) i == playIdx;
        const bool selected = r.start == selectedStart;
        const float fl = flareOf (r);

        if (playing || fl > 0.05f)
        {
            g.setColour (colour.withAlpha (juce::jmax (playing ? 0.35f : 0.0f, 0.5f * fl)));
            g.drawRoundedRectangle (body.expanded (1.5f + 2.0f * fl), 4.0f, 2.0f);
        }

        const auto header = body.withHeight (regionHeaderH);
        g.setColour (playing ? colour.brighter (0.25f + 0.4f * fl) : colour.withAlpha (0.85f));
        g.fillRoundedRectangle (header, 3.0f);

        g.setColour (selected ? juce::Colours::white.withAlpha (0.9f) : colour.withAlpha (0.8f));
        g.drawRoundedRectangle (body, 3.0f, selected ? 1.8f : 1.1f);

        // Name in the visible part of the header: full if it fits, else short.
        auto label = juce::String (glitch::effectName (r.effect)).toUpperCase();
        const auto font = juce::Font (juce::FontOptions (11.5f)).boldened();
        auto textArea = header.getIntersection (lane).reduced (5.0f, 0.0f);
        if (r.continuation)
        {
            // A small wrap arrow: this region carries on from the loop end.
            juce::Path arrow;
            const float ax = textArea.getX(), ay = header.getCentreY();
            arrow.addTriangle (ax, ay, ax + 5.0f, ay - 3.5f, ax + 5.0f, ay + 3.5f);
            g.setColour (cellStroke);
            g.fillPath (arrow);
            textArea.removeFromLeft (8.0f);
        }
        if (juce::GlyphArrangement::getStringWidth (font, label) > textArea.getWidth())
            label = shortEffectName (r.effect);
        if (juce::GlyphArrangement::getStringWidth (font, label) <= textArea.getWidth())
        {
            g.setColour (cellStroke);
            g.setFont (font);
            g.drawText (label, textArea, juce::Justification::centredLeft);
        }

        // Resize grips while hovering.
        if ((int) i == hoverIdx)
        {
            g.setColour (juce::Colours::white.withAlpha (0.75f));
            for (float gx : { body.getX() + 2.0f, body.getRight() - 4.0f })
                g.fillRoundedRectangle (gx, body.getCentreY() - 10.0f, 2.0f, 20.0f, 1.0f);
        }
    }

    // While drawing, moving or resizing: the region's length, in music and
    // time, and whether it has hit its effect's limit.
    if (drag == Drag::draw || drag == Drag::move || drag == Drag::resizeStart || drag == Drag::resizeEnd)
    {
        if (const int idx = timeline::regionAt (rs, selectedStart); idx >= 0)
        {
            const auto& r = rs[(size_t) idx];
            const auto most = processor.getMaxRegionTicks (r.effect);
            const bool atLimit = most > 0 && r.length >= most;
            auto readout = timeline::lengthLabel (r.length, processor.getDisplayBpm(), barLen);
            if (atLimit)
                readout << "  MAX";
            const auto font = juce::Font (juce::FontOptions (11.5f)).boldened();
            const float w = juce::GlyphArrangement::getStringWidth (font, readout) + 12.0f;
            const auto body = regionRect (r);
            float x = body.getRight() + 4.0f;
            if (x + w > lane.getRight())
                x = juce::jmax (lane.getX() + 2.0f, body.getX() - w - 4.0f);
            const auto tag = juce::Rectangle<float> (x, lane.getY() + regionHeaderH + 4.0f, w, 18.0f);
            g.setColour (juce::Colour (0xff0b0d10).withAlpha (0.9f));
            g.fillRoundedRectangle (tag, 4.0f);
            g.setColour (atLimit ? limitColour : glitch::effectColour (r.effect));
            g.drawRoundedRectangle (tag, 4.0f, 1.0f);
            g.setFont (font);
            g.drawText (readout, tag, juce::Justification::centred);
        }
    }

    // Past the loop length (or the song end) nothing plays.
    if (contentEnd() < last)
    {
        const float x = tickX ((double) juce::jmax (first, contentEnd()) * T);
        g.setColour (juce::Colour (0xff0b0d10).withAlpha (0.72f));
        g.fillRect (x, lane.getY(), lane.getRight() - x, lane.getHeight());
        g.setColour (lamp.withAlpha (0.8f));
        g.fillRect (x - 1.0f, lane.getY(), 2.0f, lane.getHeight());
        g.setFont (juce::Font (juce::FontOptions (11.0f)).boldened());
        g.drawText (songMode ? "END" : "LOOP", juce::Rectangle<float> (x + 4.0f, lane.getY() + 2.0f, 40.0f, 14.0f),
                    juce::Justification::centredLeft);
    }

    // The song can't grow past its last possible bar: mark that edge.
    if (songMode && songBars >= processor.getMaxSongBars() && contentEnd() <= last)
    {
        const float x = cellX (contentEnd());
        g.setColour (limitColour);
        g.fillRect (x - 2.0f, lane.getY(), 2.0f, lane.getHeight());
        g.setFont (juce::Font (juce::FontOptions (11.0f)).boldened());
        g.drawText ("SONG LIMIT", juce::Rectangle<float> (x - 84.0f, lane.getY() + 2.0f, 78.0f, 14.0f),
                    juce::Justification::centredRight);
    }

    // Hover / drop previews: the grid cell (or region) an edit would land on.
    if (mouseInside && lane.contains (mousePos))
    {
        const auto unitStart = unitAt (mousePos.x);
        const auto unitBox = juce::Rectangle<float> (tickX (unitStart), lane.getY(),
                                                     tickX (unitStart + newRegionLength()) - tickX (unitStart),
                                                     lane.getHeight()).reduced (1.0f);
        if (drag == Drag::chip)
        {
            const int idx = timeline::regionAt (rs, (std::int64_t) std::floor (tickAt (mousePos.x)));
            const auto colour = glitch::effectColour (chipDragEffect);
            const auto target = idx >= 0 ? regionRect (rs[(size_t) idx]) : unitBox;
            g.setColour (colour.withAlpha (0.3f));
            g.fillRoundedRectangle (target, 3.0f);
            g.setColour (colour);
            g.drawRoundedRectangle (target, 3.0f, 2.0f);
        }
        else if (drag == Drag::none && hoverIdx < 0)
        {
            const auto colour = glitch::effectColour (brush);
            g.setColour (colour.withAlpha (0.08f));
            g.fillRoundedRectangle (unitBox, 3.0f);
            g.setColour (colour.withAlpha (0.45f));
            g.drawRoundedRectangle (unitBox, 3.0f, 1.0f);
            g.setFont (juce::Font (juce::FontOptions (14.0f)).boldened());
            g.drawText ("+", unitBox.withHeight (regionHeaderH), juce::Justification::centred);
        }
    }

    // Playhead.
    if (playCell >= first && playCell <= last)
    {
        const float x = cellX (playCell);
        g.setColour (lamp.withAlpha (0.25f));
        g.fillRect (x - 2.5f, lane.getY(), 5.0f, lane.getHeight());
        g.setColour (lamp);
        g.fillRect (x - 0.75f, lane.getY(), 1.5f, lane.getHeight());
    }

    if (isPastSongLimit())
    {
        const auto msg = "PAST THE " + juce::String (processor.getMaxSongBars())
                         + "-BAR SONG LIMIT: SONG MODE PLAYS DRY FROM HERE";
        const auto banner = lane.withSizeKeepingCentre (juce::jmin (lane.getWidth() - 20.0f, 520.0f), 28.0f);
        g.setColour (juce::Colour (0xff0b0d10).withAlpha (0.9f));
        g.fillRoundedRectangle (banner, 6.0f);
        g.setColour (limitColour);
        g.drawRoundedRectangle (banner, 6.0f, 1.5f);
        g.setFont (juce::Font (juce::FontOptions (12.5f)).boldened());
        g.drawText (msg, banner, juce::Justification::centred);
    }
    else if (visible.empty() && drag == Drag::none)
    {
        g.setColour (textDim.withAlpha (0.8f));
        g.setFont (juce::Font (juce::FontOptions (13.5f)));
        g.drawText (songMode ? "Nothing here yet: these bars play dry. Drag an effect in, or click-drag to draw one"
                             : "Drag an effect from above onto the timeline, or click-drag here to draw one",
                    lane.withTrimmedTop (regionHeaderH).withHeight (22.0f), juce::Justification::centred);
    }

    // Chip being dragged follows the pointer.
    if (drag == Drag::chip && mouseInside)
    {
        const auto colour = glitch::effectColour (chipDragEffect);
        const auto r = juce::Rectangle<float> (64.0f, 20.0f).withCentre (mousePos);
        g.setColour (colour.withAlpha (0.9f));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (cellStroke);
        g.setFont (juce::Font (juce::FontOptions (11.5f)).boldened());
        g.drawText (shortEffectName (chipDragEffect), r, juce::Justification::centred);
    }

    g.setColour (juce::Colours::white.withAlpha (0.06f));
    g.drawRoundedRectangle (lane, 4.0f, 1.0f);
}

void GlitchTimeline::paintOverview (juce::Graphics& g)
{
    using namespace glitch::palette;
    const auto ov = overviewBounds();
    const float total = (float) (songBars * barLen);
    auto xOf = [&] (double cell) { return ov.getX() + (float) (cell / total) * ov.getWidth(); };

    g.setColour (juce::Colour (0xff1a1e24));
    g.fillRoundedRectangle (ov, 3.0f);

    for (const auto& r : songRegions)
    {
        if (r.start >= songBars * barLen * T)
            break;
        const float x0 = xOf ((double) r.start / T), x1 = juce::jmax (x0 + 1.0f, xOf ((double) r.end() / T));
        g.setColour (glitch::effectColour (r.effect).withAlpha (0.85f));
        g.fillRect (x0, ov.getY() + 2.0f, x1 - x0, ov.getHeight() - 4.0f);
    }

    const auto window = juce::Rectangle<float> (xOf (viewStart()), ov.getY(),
                                                juce::jmax (4.0f, xOf (viewStart() + viewCells()) - xOf (viewStart())),
                                                ov.getHeight());
    g.setColour (juce::Colours::white.withAlpha (0.12f));
    g.fillRoundedRectangle (window, 2.0f);
    g.setColour (juce::Colours::white.withAlpha (0.7f));
    g.drawRoundedRectangle (window, 2.0f, 1.0f);

    if (songPos >= 0.0 && songPos < total)
    {
        g.setColour (lamp);
        g.fillRect (xOf (songPos) - 0.75f, ov.getY(), 1.5f, ov.getHeight());
    }
    else if (isPastSongLimit())
    {
        g.setColour (limitColour); // the playhead has run off the end of what Song mode can hold
        g.fillRoundedRectangle (ov.getRight() - 4.0f, ov.getY(), 4.0f, ov.getHeight(), 1.5f);
    }
}

// ---------------------------------------------------------------------------
// SequencerBar
// ---------------------------------------------------------------------------
namespace
{
constexpr float slotX0 = 100.0f, slotPitch = 18.0f;
constexpr int lengthX = 396, swingX = 598;
// Song mode, left to right: FOLLOW, the arrows, ZOOM, BARS.
constexpr float arrowX = 170.0f, arrowW = 22.0f;
constexpr int zoomX = 230, zoomPillX = 268, barsX = 416;
constexpr int zoomChoices[3] = { 1, 2, 4 };
} // namespace

SequencerBar::SequencerBar (OpenGlitchAudioProcessor& proc)
    : processor (proc)
{
    if (auto* param = proc.apvts.getParameter ("pattern_select"))
    {
        patternAttachment = std::make_unique<juce::ParameterAttachment> (
            *param,
            [this] (float v)
            {
                activeSlot = juce::jlimit (0, OpenGlitchAudioProcessor::numPatterns - 1,
                                           (int) std::lround (v));
                repaint();
            });
        patternAttachment->sendInitialUpdate();
    }

    for (auto* slider : { &lengthSlider, &swingSlider })
    {
        slider->setSliderStyle (juce::Slider::LinearHorizontal);
        slider->setTextBoxStyle (juce::Slider::TextBoxRight, false, 40, 16);
        addAndMakeVisible (*slider);
    }
    lengthSlider.setColour (juce::Slider::rotarySliderFillColourId, glitch::palette::lamp);
    swingSlider.setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (0xffe040fb));
    lengthSlider.setTooltip ("Pattern length in 16th steps, up to 4 bars (64). The timeline zooms "
                             "to fit. Shorten it for odd meters and polymeter loops.");
    swingSlider.setTooltip ("Swing: every second 16th fires late.");

    lengthAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        proc.apvts, "seq_length", lengthSlider);
    swingAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        proc.apvts, "seq_swing", swingSlider);

    barsSlider.setSliderStyle (juce::Slider::IncDecButtons);
    barsSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 44, 20);
    maxBars = proc.getMaxSongBars();
    barsSlider.setRange (1.0, (double) maxBars, 1.0);
    barsSlider.setValue ((double) proc.getSongBars(), juce::dontSendNotification);
    barsSlider.setTooltip ("Song length in bars: how far the timeline scrolls. DAWs don't tell "
                           "plugins how long a project is, so set it here; it also grows by itself "
                           "when playback runs past the end, up to about 34 minutes at 120 BPM "
                           "(1024 bars of 4/4).");
    barsSlider.onValueChange = [this] { processor.setSongBars ((int) barsSlider.getValue()); };
    addChildComponent (barsSlider);

    if (auto* param = proc.apvts.getParameter ("seq_mode"))
    {
        modeAttachment = std::make_unique<juce::ParameterAttachment> (
            *param,
            [this] (float v)
            {
                songMode = v >= 0.5f;
                updateVisibility();
                repaint();
            });
        modeAttachment->sendInitialUpdate();
    }
    zoom = proc.getTimelineZoom();
    follow = proc.getTimelineFollow();
}

void SequencerBar::updateVisibility()
{
    lengthSlider.setVisible (! songMode);
    barsSlider.setVisible (songMode);
}

void SequencerBar::refresh()
{
    const int z = processor.getTimelineZoom();
    const bool f = processor.getTimelineFollow();
    if (z != zoom || f != follow)
    {
        zoom = z;
        follow = f;
        repaint();
    }
    if (const int m = processor.getMaxSongBars(); m != maxBars) // the meter changed
    {
        maxBars = m;
        barsSlider.setRange (1.0, (double) maxBars, 1.0);
    }
    const int b = processor.getSongBars();
    const int s = processor.getTimelineScroll();
    if (b != bars || s != scroll)
    {
        bars = b;
        scroll = s;
        repaint(); // the arrows grey out at either end
    }
    if ((int) barsSlider.getValue() != bars && ! barsSlider.isMouseButtonDown()
        && ! barsSlider.hasKeyboardFocus (true))
        barsSlider.setValue ((double) bars, juce::dontSendNotification);
}

bool SequencerBar::canScroll (int dir) const
{
    return dir < 0 ? scroll > 0 : scroll < bars - zoom;
}

juce::Rectangle<float> SequencerBar::modeBounds (int mode) const
{
    return { (float) mode * 45.0f, 3.0f, 43.0f, (float) getHeight() - 6.0f };
}

juce::Rectangle<float> SequencerBar::slotBounds (int slot) const
{
    return { slotX0 + (float) slot * slotPitch, 3.0f, slotPitch - 2.0f, (float) getHeight() - 6.0f };
}

juce::Rectangle<float> SequencerBar::followBounds() const
{
    return { slotX0, 3.0f, 64.0f, (float) getHeight() - 6.0f };
}

juce::Rectangle<float> SequencerBar::arrowBounds (int dir) const
{
    return { arrowX + (dir < 0 ? 0.0f : arrowW + 4.0f), 3.0f, arrowW, (float) getHeight() - 6.0f };
}

juce::Rectangle<float> SequencerBar::zoomBounds (int index) const
{
    return { (float) zoomPillX + (float) index * 46.0f, 3.0f, 43.0f, (float) getHeight() - 6.0f };
}

juce::String SequencerBar::getTooltip()
{
    const auto pos = getMouseXYRelative().toFloat();
    if (modeBounds (0).contains (pos) || modeBounds (1).contains (pos))
        return "LOOP repeats the pattern (up to 4 bars). SONG gives every bar of the song its "
               "own glitches: whatever you place plays once, right there. Automatable.";
    if (songMode)
    {
        if (followBounds().contains (pos))
            return "Follow: page the timeline along with the playhead. Scrolling by hand turns it off.";
        if (arrowBounds (-1).contains (pos) || arrowBounds (1).contains (pos))
            return "Scroll the timeline one bar (shift: a whole screen). Turns Follow off. "
                   "The mouse wheel and the overview strip scroll too.";
        for (int i = 0; i < 3; ++i)
            if (zoomBounds (i).contains (pos))
                return "How many bars the timeline shows at once.";
        return {};
    }
    for (int slot = 0; slot < OpenGlitchAudioProcessor::numPatterns; ++slot)
        if (slotBounds (slot).contains (pos))
            return "Pattern " + juce::String (slot + 1)
                   + ": click to switch. Shift-click copies the current pattern here. "
                     "MIDI notes 36-51 switch patterns live.";
    return {};
}

void SequencerBar::resized()
{
    lengthSlider.setBounds (lengthX + 48, 0, swingX - lengthX - 54, getHeight());
    barsSlider.setBounds (barsX + 34, 2, 120, getHeight() - 4);
    swingSlider.setBounds (swingX + 40, 0, juce::jmax (60, getWidth() - swingX - 40), getHeight());
}

void SequencerBar::mouseDown (const juce::MouseEvent& e)
{
    for (int mode = 0; mode < 2; ++mode)
    {
        if (modeBounds (mode).contains (e.position))
        {
            if (modeAttachment != nullptr)
                modeAttachment->setValueAsCompleteGesture ((float) mode);
            return;
        }
    }

    if (songMode)
    {
        if (followBounds().contains (e.position))
        {
            follow = ! follow;
            processor.setTimelineFollow (follow);
            repaint();
            return;
        }
        for (int dir : { -1, 1 })
        {
            if (arrowBounds (dir).contains (e.position))
            {
                if (canScroll (dir) && onScroll)
                    onScroll (dir * (e.mods.isShiftDown() ? zoom : 1));
                return;
            }
        }
        for (int i = 0; i < 3; ++i)
        {
            if (zoomBounds (i).contains (e.position))
            {
                zoom = zoomChoices[i];
                processor.setTimelineZoom (zoom);
                repaint();
                return;
            }
        }
        return;
    }

    for (int slot = 0; slot < OpenGlitchAudioProcessor::numPatterns; ++slot)
    {
        if (slotBounds (slot).contains (e.position))
        {
            if (e.mods.isShiftDown())
                processor.copyActivePatternTo (slot); // copy current pattern here, then switch
            else if (patternAttachment != nullptr)
                patternAttachment->setValueAsCompleteGesture ((float) slot);
            return;
        }
    }
}

void SequencerBar::paint (juce::Graphics& g)
{
    using namespace glitch::palette;
    const auto accent = glitch::effectColour (3);

    // A lit pill: the shared look of the mode, follow and zoom switches.
    auto pill = [&] (juce::Rectangle<float> r, const juce::String& label, bool on, juce::Colour colour)
    {
        if (on)
        {
            g.setColour (colour.withAlpha (0.3f));
            g.fillRoundedRectangle (r.expanded (2.0f), 6.0f);
        }
        g.setColour (on ? colour : cellOff);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (on ? colour.brighter (0.5f) : cellStroke);
        g.drawRoundedRectangle (r, 4.0f, 1.0f);
        g.setColour (on ? bg : textDim);
        g.setFont (juce::Font (juce::FontOptions (11.5f)).boldened());
        g.drawText (label, r, juce::Justification::centred);
    };

    pill (modeBounds (0), "LOOP", ! songMode, accent);
    pill (modeBounds (1), "SONG", songMode, lcd);

    g.setColour (textDim);
    g.setFont (juce::Font (juce::FontOptions (12.0f)).boldened());
    g.drawText ("SWING", swingX, 0, 40, getHeight(), juce::Justification::centredLeft);

    if (songMode)
    {
        pill (followBounds(), "FOLLOW", follow, lcd);
        for (int dir : { -1, 1 })
        {
            const auto r = arrowBounds (dir);
            const bool enabled = canScroll (dir);
            g.setColour (cellOff);
            g.fillRoundedRectangle (r, 4.0f);
            g.setColour (cellStroke);
            g.drawRoundedRectangle (r, 4.0f, 1.0f);
            const auto c = r.getCentre();
            juce::Path tri;
            tri.addTriangle (c.x + 3.5f * (float) dir, c.y,
                             c.x - 3.0f * (float) dir, c.y - 5.0f,
                             c.x - 3.0f * (float) dir, c.y + 5.0f);
            g.setColour (enabled ? lcd : textDim.withAlpha (0.35f));
            g.fillPath (tri);
        }
        g.setColour (textDim);
        g.setFont (juce::Font (juce::FontOptions (12.0f)).boldened());
        g.drawText ("ZOOM", zoomX, 0, 38, getHeight(), juce::Justification::centredLeft);
        g.drawText ("BARS", barsX, 0, 34, getHeight(), juce::Justification::centredLeft);
        for (int i = 0; i < 3; ++i)
            pill (zoomBounds (i), juce::String (zoomChoices[i]) + (i == 0 ? " BAR" : " BARS"),
                  zoom == zoomChoices[i], lcd);
        return;
    }

    g.drawText ("LENGTH", lengthX, 0, 48, getHeight(), juce::Justification::centredLeft);
    for (int slot = 0; slot < OpenGlitchAudioProcessor::numPatterns; ++slot)
    {
        const auto r = slotBounds (slot);
        const bool isActive = slot == activeSlot;
        if (isActive)
        {
            g.setColour (accent.withAlpha (0.35f));
            g.fillRoundedRectangle (r.expanded (3.0f), 6.0f);
        }
        g.setColour (isActive ? accent : cellOff);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (isActive ? accent.brighter (0.5f) : cellStroke);
        g.drawRoundedRectangle (r, 4.0f, 1.0f);
        g.setColour (isActive ? bg : textDim);
        g.setFont (juce::Font (juce::FontOptions (11.0f)).boldened());
        g.drawText (juce::String (slot + 1), r, juce::Justification::centred);
    }
}

// ---------------------------------------------------------------------------
// EffectPanel
// ---------------------------------------------------------------------------
GateStepsView::GateStepsView (juce::AudioProcessorValueTreeState& state)
{
    for (int i = 0; i < glitch2::maxGateSteps; ++i)
    {
        auto* param = state.getParameter ("g2_gate_level_" + juce::String (i + 1));
        jassert (param != nullptr);
        attachments.push_back (std::make_unique<juce::ParameterAttachment> (*param, [this, i] (float v)
        {
            levels[(size_t) i] = v;
            repaint();
        }));
        attachments.back()->sendInitialUpdate();
    }
    stepsAttachment = std::make_unique<juce::ParameterAttachment> (*state.getParameter ("g2_gate_steps"), [this] (float v)
    {
        steps = juce::jlimit (1, glitch2::maxGateSteps, juce::roundToInt (v));
        repaint();
    });
    stepsAttachment->sendInitialUpdate();
}

void GateStepsView::paint (juce::Graphics& g)
{
    g.setColour (glitch::palette::cellOff);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 3.0f);
    const float w = (float) getWidth() / (float) steps, h = (float) getHeight() - 4.0f;
    for (int i = 0; i < steps; ++i)
    {
        const float level = juce::jmax (2.0f, h * levels[(size_t) i]);
        g.setColour (colour.withAlpha (levels[(size_t) i] > 0.0f ? 0.9f : 0.35f));
        g.fillRect ((float) i * w + 1.0f, 2.0f + h - level, w - 2.0f, level);
    }
}

void GateStepsView::setFrom (juce::Point<float> p)
{
    const int i = juce::jlimit (0, steps - 1, (int) (p.x / (float) getWidth() * (float) steps));
    auto& attachment = *attachments[(size_t) i];
    if (! touched[(size_t) i])
    {
        touched[(size_t) i] = true;
        attachment.beginGesture();
    }
    float v = juce::jlimit (0.0f, 1.0f, 1.0f - (p.y - 2.0f) / ((float) getHeight() - 4.0f));
    if (v < 0.04f) v = 0.0f; // the ends are easy to hit
    if (v > 0.96f) v = 1.0f;
    attachment.setValueAsPartOfGesture (v);
}

void GateStepsView::mouseDown (const juce::MouseEvent& e) { setFrom (e.position); }
void GateStepsView::mouseDrag (const juce::MouseEvent& e) { setFrom (e.position); }
void GateStepsView::mouseUp (const juce::MouseEvent&)
{
    for (size_t i = 0; i < touched.size(); ++i)
        if (std::exchange (touched[i], false))
            attachments[i]->endGesture();
}

void LinkButton::paintButton (juce::Graphics& g, bool highlighted, bool)
{
    const bool on = getToggleState();
    const auto c = getLocalBounds().toFloat().getCentre();
    const auto turn = juce::AffineTransform::rotation (-juce::MathConstants<float>::pi / 4.0f, c.x, c.y);
    g.setColour (on ? colour : glitch::palette::textDim.withAlpha (highlighted ? 1.0f : 0.6f));
    // Two links: overlapping while on, pulled apart while off.
    const float w = 10.0f, h = 6.5f, offset = on ? 3.6f : 6.2f;
    for (float side : { -1.0f, 1.0f })
    {
        juce::Path link;
        link.addRoundedRectangle (c.x + side * offset - w * 0.5f, c.y - h * 0.5f, w, h, h * 0.5f);
        g.strokePath (link, juce::PathStrokeType (1.8f), turn);
    }
}

EffectPanel::EffectPanel (juce::AudioProcessorValueTreeState& state)
    : stateRef (state), gateSteps (state)
{
    using namespace glitch::palette;

    title.setFont (juce::Font (juce::FontOptions (18.0f)).boldened());
    addAndMakeVisible (title);
    blurb.setFont (juce::Font (juce::FontOptions (13.0f)));
    blurb.setColour (juce::Label::textColourId, textDim);
    addAndMakeVisible (blurb);

    knobsForEffect[4] = { addKnob (state, "fx_shuffle_range", "RANGE",
                                   "How many steps back the shuffler may dig.") };
    knobsForEffect[5] = { addKnob (state, "fx_rev_left", "LEFT",
                                   "How much of the left channel plays reversed."),
                          addKnob (state, "fx_rev_right", "RIGHT",
                                   "How much of the right channel plays reversed. Split them for ping-pong reversals.") };
    knobsForEffect[6] = { addKnob (state, "fx_crush_rate", "RATE",
                                   "Sample-rate decimation target."),
                          addKnob (state, "fx_crush_drive", "DRIVE",
                                   "Pushes the wreckage into a hard clip."),
                          addKnob (state, "fx_crush_bits", "BITS",
                                   "Bit depth. 16 is transparent; low values chew the signal.") };
    knobsForEffect[7] = { addKnob (state, "fx_gate_rate", "RATE",
                                   "Chops per step."),
                          addKnob (state, "fx_gate_duty", "DUTY",
                                   "Size of the holes the gate cuts.") };
    knobsForEffect[8] = { addKnob (state, "fx_delay_div", "TIME",
                                   "Echo time in step lengths."),
                          addKnob (state, "fx_delay_feedback", "FEEDBACK",
                                   "Echo regeneration (damped).") };
    knobsForEffect[9] = { addKnob (state, "fx_stretch_speed", "SPEED",
                                   "Playback speed. Half speed is an octave down.") };

    // Glitch 2 versions
    auto knob = [&] (const char* id, const char* name, const char* tip) { return addKnob (state, id, name, tip); };
    const char* const envTips[2] = { "How quickly the level follower rises.", "How quickly the level follower falls." };
    knobsForGlitch2[1] = { knob ("g2_tape_down", "SLOW DOWN", "How long the tape takes to stop. Region = the whole region."),
                           knob ("g2_tape_up", "SPEED UP", "How long it takes to get back to speed. Not used when PLAY MODE is Stop.") };
    selectorForGlitch2[1] = addSelector ("g2_tape_mode", "PLAY MODE", "What the tape does. Stop/Start and Start/Stop keep cycling.");
    auto* modFreq = knob ("g2_mod_freq", "FREQ", "Oscillator frequency. Slow is tremolo, fast turns drums into robot bells.");
    auto* modFm = knob ("g2_mod_fm", "FREQ MOD", "How far the input level pushes the frequency up or down. MORE has its ATTACK and RELEASE.");
    auto* modAttack = knob ("g2_mod_attack", "ATTACK", "How quickly FREQ MOD reacts when the input gets louder.");
    auto* modRelease = knob ("g2_mod_release", "RELEASE", "How quickly FREQ MOD lets go when the input gets quieter.");
    knobsForGlitch2[2] = { modFreq, knob ("g2_mod_depth", "DEPTH", "How far the oscillator modulates the input. 100% is full ring modulation."),
                           modFm };
    selectorForGlitch2[2] = addSelector ("fx_mod_sync", "SYNC", "Locks the frequency to the tempo. Free uses the FREQ knob.");
    // FREQ stays in view because OSC VOL is there to tune it by ear, and
    // FREQ MOD because ATTACK and RELEASE shape it.
    moreKnobs[2] = { modFreq,
                     knob ("g2_mod_osc", "OSC VOL", "Mixes in the oscillator itself. Turn it up to tune FREQ by ear."),
                     knob ("g2_mod_spread", "SPREAD", "Phase difference between left and right, up to 180 degrees."),
                     modFm, modAttack, modRelease };
    grayOutUnless ("fx_mod_sync", { modFreq }, [] (float sync) { return sync < 0.5f; });
    grayOutUnless ("g2_mod_fm", { modAttack, modRelease }, [] (float fm) { return std::abs (fm) >= 0.5f; }); // shows as 0
    knobsForGlitch2[3] = { knob ("g2_retrig_start", "INITIAL", "Length of the first repeat."),
                           knob ("g2_retrig_end", "FINAL", "Length of the repeats once the glide is over."),
                           knob ("g2_retrig_glide", "GLIDE", "How much of the region it takes to get from INITIAL to FINAL. 100% uses all of it; above that, the region ends before FINAL."),
                           knob ("g2_retrig_decay", "DECAY", "Fades the repeats out. 100% reaches silence as the region ends, 200% halfway through."),
                           knob ("g2_retrig_pitch", "PITCH", "Pitch of the repeats in semitones. It changes their speed, not their length.") };
    linkButton.setComponentID ("retrigLink");
    linkButton.setTooltip ("Links FINAL to INITIAL, so every repeat has the same length. Moving FINAL unlinks them.");
    linkButton.onClick = [this] { retrigLinkAttachment->setValueAsCompleteGesture (retrigLinked ? 0.0f : 1.0f); };
    addChildComponent (linkButton);
    retrigStartAttachment = std::make_unique<juce::ParameterAttachment> (*state.getParameter ("g2_retrig_start"), [this] (float v)
    {
        retrigStart = v;
        if (retrigLinked)
            retrigEndAttachment->setValueAsCompleteGesture (v);
    });
    retrigEndAttachment = std::make_unique<juce::ParameterAttachment> (*state.getParameter ("g2_retrig_end"), [this] (float v)
    {
        retrigEnd = v;
        if (retrigLinked && std::abs (retrigEnd - retrigStart) > 0.5f)
            retrigLinkAttachment->setValueAsCompleteGesture (0.0f);
    });
    retrigLinkAttachment = std::make_unique<juce::ParameterAttachment> (*state.getParameter ("g2_retrig_link"), [this] (float v)
    {
        retrigLinked = v > 0.5f;
        linkButton.setToggleState (retrigLinked, juce::dontSendNotification);
        if (retrigLinked)
            retrigEndAttachment->setValueAsCompleteGesture (retrigStart);
    });
    for (auto* attachment : { retrigStartAttachment.get(), retrigEndAttachment.get(), retrigLinkAttachment.get() })
        attachment->sendInitialUpdate();
    grayOutUnless ("g2_retrig_link", { knobsForGlitch2[3][2] }, [] (float linked) { return linked < 0.5f; }); // nothing to glide between
    knobsForGlitch2[4] = { knob ("g2_shuf_min", "MIN", "Shortest slice."),
                           knob ("g2_shuf_max", "MAX", "Longest slice."),
                           knob ("g2_shuf_chance", "SHUFFLE", "Chance that a slice comes from earlier in the region."),
                           knob ("g2_shuf_range", "RANGE", "How far back slices may come from."),
                           knob ("g2_shuf_repeat", "REPEAT", "Chance that the last slice plays again."),
                           knob ("g2_shuf_reverse", "REVERSE", "Chance that a slice plays backwards.") };
    selectorForGlitch2[4] = addSelector ("g2_shuf_feel", "FEEL", "Straight, triplet or dotted slice lengths.");
    knobsForGlitch2[5] = { knob ("g2_rev_time", "TIME", "Distance played before turning round. 1/2 region plays the first half, then plays it back in reverse."),
                           knob ("g2_rev_a", "POINT A", "Where the backward pass turns round, as a share of TIME."),
                           knob ("g2_rev_b", "POINT B", "Where the forward pass turns round, as a share of TIME.") };
    knobsForGlitch2[6] = { knob ("g2_lofi_freq", "FREQ", "Sample rate, with no smoothing or anti-aliasing."),
                           knob ("g2_lofi_bits", "BITS", "Bit depth. 13 leaves it alone."),
                           knob ("g2_lofi_fm", "FM", "How far the input level pushes FREQ up or down."),
                           knob ("g2_lofi_attack", "ATTACK", envTips[0]),
                           knob ("g2_lofi_release", "RELEASE", envTips[1]) };
    selectorForGlitch2[6] = addSelector ("g2_lofi_type", "TYPE", "Signed has a true zero; Unsigned doesn't, so quiet parts buzz.");
    knobsForGlitch2[7] = { knob ("g2_gate_step", "STEP", "Length of one step."),
                           knob ("g2_gate_steps", "STEPS", "How many steps before the levels repeat."),
                           knob ("g2_gate_smooth", "SMOOTH", "How much of each step is spent gliding to its level.") };
    knobsForGlitch2[8] = { knob ("g2_delay_time", "TIME", "Echo time."),
                           knob ("g2_delay_slew", "SLEW", "How quickly the echo time follows a change; low values bend the pitch for longer."),
                           knob ("g2_delay_feedback", "FEEDBACK", "How much of each echo repeats."),
                           knob ("g2_delay_send", "SEND", "Level into the delay."),
                           knob ("g2_delay_return", "RETURN", "Level of the echoes."),
                           knob ("g2_delay_spread", "SPREAD", "Lengthens the echo time of one channel by up to half.") };
    knobsForGlitch2[9] = { knob ("g2_str_speed", "SPEED", "How fast time passes. 100% is normal speed; pitch doesn't change."),
                           knob ("g2_str_grain", "GRAIN", "Length of the grains."),
                           knob ("g2_str_smooth", "SMOOTH", "How much of each grain is spent crossfading."),
                           knob ("g2_str_jitter", "JITTER", "Random grain lengths, separately for left and right."),
                           knob ("g2_str_gm", "GM", "How far the input level changes the grain length."),
                           knob ("g2_str_attack", "ATTACK", envTips[0]),
                           knob ("g2_str_release", "RELEASE", envTips[1]) };
    grayOutUnless ("g2_tape_mode", { knobsForGlitch2[1][1] }, [] (float mode) { return juce::roundToInt (mode) != 1; }); // Stop

    moreButton.setComponentID ("moreControls");
    moreButton.onClick = [this]
    {
        showingMore = ! showingMore;
        showVersion (showingGlitch2);
    };
    addChildComponent (moreButton);

    gateSteps.setTooltip ("Level of each step. Drag across to draw.");
    addChildComponent (gateSteps);

    for (auto* b : { &glitch2Button, &openGlitchButton })
    {
        b->setTooltip ("A/B: plays this effect the way Glitch 2 does, or with OpenGlitch's own version. "
                       "Each has its own controls. Shift-click switches every effect that has both.");
        b->setConnectedEdges (b == &glitch2Button ? juce::Button::ConnectedOnRight : juce::Button::ConnectedOnLeft);
        b->onClick = [this, b] { chooseVersion (b == &glitch2Button); };
        addAndMakeVisible (*b);
    }
    glitch2Button.setComponentID ("versionGlitch2");
    openGlitchButton.setComponentID ("versionOpenGlitch");

    outCaption.setText ("OUTPUT", juce::dontSendNotification);
    outCaption.setFont (juce::Font (juce::FontOptions (13.5f)).boldened());
    outCaption.setColour (juce::Label::textColourId, glitch::palette::textDim);
    addAndMakeVisible (outCaption);
    if (auto* modeParam = dynamic_cast<juce::AudioParameterChoice*> (
            state.getParameter ("fx1_post_mode")))
        outModeBox.addItemList (modeParam->choices, 1);
    outModeBox.setTooltip ("Per-effect output filter. The shared output stage snaps to the "
                           "firing effect's settings on every trigger.");
    addAndMakeVisible (outModeBox);
    sweepLabel.setText ("SWEEP", juce::dontSendNotification);
    sweepLabel.setFont (juce::Font (juce::FontOptions (12.5f)).boldened());
    sweepLabel.setColour (juce::Label::textColourId, glitch::palette::textDim);
    sweepLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (sweepLabel);
    if (auto* shapeParam = dynamic_cast<juce::AudioParameterChoice*> (
            state.getParameter ("fx1_sweep_shape")))
        sweepBox.addItemList (shapeParam->choices, 1);
    sweepBox.setTooltip ("Sweep envelope for the output filter across the step - "
                         "the original's waveform-button row.");
    addAndMakeVisible (sweepBox);

    static const char* const outNames[numOutKnobs] = { "FREQ", "PAN", "MIX", "GAIN", "SWP AMT" };
    static const char* const outTips[numOutKnobs] = {
        "Output filter cutoff for this effect's steps.",
        "Stereo position for this effect's steps.",
        "Wet/dry blend for this effect's steps.",
        "Level trim for this effect's steps.",
        "Sweep range in octaves. Negative sweeps downward."
    };
    for (int k = 0; k < numOutKnobs; ++k)
    {
        outKnobs[k].slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        outKnobs[k].slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 62, 14);
        outKnobs[k].slider.setTooltip (outTips[k]);
        addAndMakeVisible (outKnobs[k].slider);
        outKnobs[k].label.setText (outNames[k], juce::dontSendNotification);
        outKnobs[k].label.setFont (juce::Font (juce::FontOptions (12.5f)).boldened());
        outKnobs[k].label.setColour (juce::Label::textColourId, glitch::palette::textDim);
        outKnobs[k].label.setJustificationType (juce::Justification::centred);
        addAndMakeVisible (outKnobs[k].label);
    }

    setEffect (3);
}

EffectPanel::Knob* EffectPanel::addKnob (juce::AudioProcessorValueTreeState& state,
                                         const char* paramID, const char* name,
                                         const char* tooltip)
{
    auto knob = std::make_unique<Knob>();
    knob->slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    knob->slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 78, 16);
    knob->slider.setTooltip (tooltip);
    knob->slider.setComponentID (paramID);
    addChildComponent (knob->slider);

    knob->nameLabel.setText (name, juce::dontSendNotification);
    knob->nameLabel.setFont (juce::Font (juce::FontOptions (13.5f)).boldened());
    knob->nameLabel.setColour (juce::Label::textColourId, glitch::palette::textDim);
    knob->nameLabel.setJustificationType (juce::Justification::centred);
    addChildComponent (knob->nameLabel);

    knob->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        state, paramID, knob->slider);

    knobs.push_back (std::move (knob));
    return knobs.back().get();
}

EffectPanel::Selector* EffectPanel::addSelector (const char* paramID, const char* name, const char* tooltip)
{
    auto selector = std::make_unique<Selector>();
    if (auto* param = dynamic_cast<juce::AudioParameterChoice*> (stateRef.getParameter (paramID)))
        selector->box.addItemList (param->choices, 1);
    selector->box.setTooltip (tooltip);
    addChildComponent (selector->box);
    selector->nameLabel.setText (name, juce::dontSendNotification);
    selector->nameLabel.setFont (juce::Font (juce::FontOptions (12.5f)).boldened());
    selector->nameLabel.setColour (juce::Label::textColourId, glitch::palette::textDim);
    selector->nameLabel.setJustificationType (juce::Justification::centred);
    addChildComponent (selector->nameLabel);
    selector->attachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        stateRef, paramID, selector->box);
    selectors.push_back (std::move (selector));
    return selectors.back().get();
}

void EffectPanel::chooseVersion (bool useGlitch2)
{
    const bool all = juce::ModifierKeys::currentModifiers.isShiftDown();
    for (int n = 1; n <= 9; ++n)
        if (all || n == currentEffect)
            if (auto* param = stateRef.getParameter ("fx" + juce::String (n) + "_engine"))
            {
                param->beginChangeGesture();
                param->setValueNotifyingHost (useGlitch2 ? 0.0f : 1.0f);
                param->endChangeGesture();
            }
}

const std::vector<EffectPanel::Knob*>& EffectPanel::shownKnobs() const
{
    return (! showingGlitch2 ? knobsForEffect : showingMore ? moreKnobs : knobsForGlitch2)[(size_t) currentEffect];
}

void EffectPanel::grayOutUnless (const char* paramID, std::vector<Knob*> dependents, std::function<bool (float)> used)
{
    grayOutAttachments.push_back (std::make_unique<juce::ParameterAttachment> (
        *stateRef.getParameter (paramID), [knobsToGray = std::move (dependents), isUsed = std::move (used)] (float v)
        {
            for (auto* knob : knobsToGray)
            {
                knob->slider.setEnabled (isUsed (v));
                knob->slider.setAlpha (isUsed (v) ? 1.0f : 0.3f);
                knob->nameLabel.setAlpha (isUsed (v) ? 1.0f : 0.3f);
            }
        }));
    grayOutAttachments.back()->sendInitialUpdate();
}

// Swaps in the controls of the version that plays.
void EffectPanel::showVersion (bool isGlitch2)
{
    showingGlitch2 = isGlitch2;
    const auto colour = glitch::effectColour (currentEffect);
    blurb.setText (isGlitch2 ? glitch::glitch2Blurb (currentEffect) : glitch::effectBlurb (currentEffect),
                   juce::dontSendNotification);

    for (auto& knob : knobs)
    {
        knob->slider.setVisible (false);
        knob->nameLabel.setVisible (false);
    }
    for (auto* knob : shownKnobs())
    {
        knob->slider.setColour (juce::Slider::rotarySliderFillColourId, colour);
        knob->slider.setVisible (true);
        knob->nameLabel.setVisible (true);
    }
    for (auto& selector : selectors)
    {
        const bool shown = isGlitch2 && ! showingMore && selector.get() == selectorForGlitch2[(size_t) currentEffect];
        selector->box.setVisible (shown);
        selector->nameLabel.setVisible (shown);
    }
    gateSteps.setColour (colour);
    gateSteps.setVisible (isGlitch2 && currentEffect == 7);
    linkButton.setColour (colour);
    linkButton.setVisible (isGlitch2 && currentEffect == 3);
    moreButton.setVisible (isGlitch2 && ! moreKnobs[(size_t) currentEffect].empty());
    moreButton.setButtonText (showingMore ? "BACK" : "MORE");
    moreButton.setTooltip (showingMore ? "Back to the main controls." : "Shows this effect's other controls.");
    moreButton.setColour (juce::TextButton::buttonColourId, showingMore ? colour : glitch::palette::cellOff);
    moreButton.setColour (juce::TextButton::textColourOffId, showingMore ? juce::Colours::black : glitch::palette::textDim);
    outModeBox.setItemEnabled (5, isGlitch2); // bandstop

    for (auto* b : { &glitch2Button, &openGlitchButton })
    {
        b->setVisible (currentEffect >= OpenGlitchAudioProcessor::firstWithTwoVersions);
        const bool on = (b == &glitch2Button) == isGlitch2;
        b->setColour (juce::TextButton::buttonColourId, on ? colour : glitch::palette::cellOff);
        b->setColour (juce::TextButton::textColourOffId, on ? juce::Colours::black : glitch::palette::textDim);
    }

    resized();
    repaint();
}

void EffectPanel::setEffect (int effectIndex)
{
    if (effectIndex != currentEffect)
        showingMore = false;
    currentEffect = juce::jlimit (1, 9, effectIndex);
    const auto colour = glitch::effectColour (currentEffect);

    title.setText (juce::String (glitch::effectName (currentEffect)).toUpperCase(),
                   juce::dontSendNotification);
    title.setColour (juce::Label::textColourId, colour);

    // Rebind the OUTPUT strip to this effect's parameters.
    const auto pid = [this] (const char* s) { return "fx" + juce::String (currentEffect) + "_" + s; };
    outModeAttachment.reset();
    outModeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        stateRef, pid ("post_mode"), outModeBox);
    static const char* const outIds[numOutKnobs] = { "post_freq", "pan", "mix", "gain", "sweep_amt" };
    for (int k = 0; k < numOutKnobs; ++k)
    {
        outKnobs[k].attachment.reset();
        outKnobs[k].slider.setColour (juce::Slider::rotarySliderFillColourId, colour);
        outKnobs[k].attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            stateRef, pid (outIds[k]), outKnobs[k].slider);
    }
    sweepAttachment.reset();
    sweepAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        stateRef, pid ("sweep_shape"), sweepBox);

    versionAttachment.reset();
    if (currentEffect < OpenGlitchAudioProcessor::firstWithTwoVersions)
    {
        showVersion (true);
        return;
    }
    versionAttachment = std::make_unique<juce::ParameterAttachment> (
        *stateRef.getParameter (pid ("engine")), [this] (float v) { showVersion (v < 0.5f); });
    versionAttachment->sendInitialUpdate();
}

void EffectPanel::resized()
{
    title.setBounds (56, 8, 126, 24);
    glitch2Button.setBounds (186, 9, 82, 22);
    openGlitchButton.setBounds (268, 9, 98, 22);
    moreButton.setBounds (306, 9, 60, 22);
    blurb.setFont (juce::Font (juce::FontOptions (13.5f)));
    blurb.setBounds (14, 30, getWidth() - 28, 30);

    int x = 10;
    const int top = 62;
    const auto& shown = shownKnobs();
    auto* selector = showingGlitch2 && ! showingMore ? selectorForGlitch2[(size_t) currentEffect] : nullptr;
    // Up to eight controls share the row, so they shrink to fit. A selector
    // that doesn't fit beside full-size knobs takes 78 pixels.
    const int room = getWidth() - 20 - (selector != nullptr ? 82 : 0) - (gateSteps.isVisible() ? 150 : 0)
                         - (linkButton.isVisible() ? 24 : 0);
    const int knobW = juce::jmin (84, room / juce::jmax (1, (int) shown.size()) - (shown.size() > 4 ? 0 : 4));
    const float nameHeight = knobW >= 70 ? 13.5f : knobW >= 50 ? 11.0f : 10.0f;
    for (auto* knob : shown)
    {
        knob->nameLabel.setFont (juce::Font (juce::FontOptions (nameHeight)).boldened());
        knob->nameLabel.setBorderSize ({});
        knob->nameLabel.setBounds (x, top, knobW, 14);
        knob->slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, juce::jmin (78, knobW), 16);
        knob->slider.setBounds (x, top + 14, knobW, 84);
        x += knobW + (shown.size() > 4 ? 0 : 4);
        if (linkButton.isVisible() && knob == shown.front()) // sits between INITIAL and FINAL
        {
            linkButton.setBounds (x, top + 32, 24, 24);
            x += 24;
        }
    }
    if (selector != nullptr)
    {
        selector->nameLabel.setBounds (x + 2, top, 78, 14);
        selector->box.setBounds (x + 2, top + 32, 78, 22);
    }
    gateSteps.setBounds (x + 6, top + 6, getWidth() - x - 16, 82);

    const int outTop = getHeight() - 92;
    outCaption.setBounds (14, outTop, 70, 14);
    outModeBox.setBounds (14, outTop + 18, 84, 21);
    sweepLabel.setBounds (14, outTop + 42, 84, 12);
    sweepBox.setBounds (14, outTop + 55, 84, 21);
    int ox = 106;
    for (int k = 0; k < numOutKnobs; ++k)
    {
        outKnobs[k].label.setBounds (ox, outTop, 52, 13);
        outKnobs[k].slider.setBounds (ox, outTop + 13, 52, getHeight() - outTop - 18);
        ox += 54;
    }
}

void EffectPanel::paint (juce::Graphics& g)
{
    using namespace glitch::palette;
    auto bounds = getLocalBounds().toFloat();
    g.setColour (panel);
    g.fillRoundedRectangle (bounds, 6.0f);
    g.setColour (juce::Colours::white.withAlpha (0.05f));
    g.fillRect (6.0f, 1.0f, bounds.getWidth() - 12.0f, 1.0f);
    const auto colour = glitch::effectColour (currentEffect);
    g.setColour (colour.withAlpha (0.9f));
    g.fillRoundedRectangle (0.0f, 0.0f, 4.0f, bounds.getHeight(), 2.0f);
    g.setColour (cellStroke);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 6.0f, 1.0f);

    // The original's numbered flag tab, pointing at the effect name.
    juce::Path tab;
    tab.startNewSubPath (12.0f, 8.0f);
    tab.lineTo (38.0f, 8.0f);
    tab.lineTo (47.0f, 20.0f);
    tab.lineTo (38.0f, 32.0f);
    tab.lineTo (12.0f, 32.0f);
    tab.closeSubPath();
    g.setColour (colour);
    g.fillPath (tab);
    g.setFont (juce::Font (juce::FontOptions (16.0f)).boldened());
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.drawText (juce::String (currentEffect), 13, 9, 26, 24, juce::Justification::centred);
    g.setColour (juce::Colours::white);
    g.drawText (juce::String (currentEffect), 12, 8, 26, 24, juce::Justification::centred);
}

// ---------------------------------------------------------------------------
// LfoPanel
// ---------------------------------------------------------------------------
LfoPanel::LfoPanel (OpenGlitchAudioProcessor& proc)
    : processor (proc)
{
    auto& state = proc.apvts;
    for (int n = 0; n < 2; ++n)
    {
        auto& col = columns[n];
        const auto id = [n] (const char* s) { return "lfo" + juce::String (n + 1) + "_" + s; };

        auto setupBox = [&] (juce::ComboBox& box, const char* param,
                             std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>& att)
        {
            if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (
                    state.getParameter (id (param))))
            {
                box.addItemList (choice->choices, 1);
                addAndMakeVisible (box);
                att = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
                    state, id (param), box);
            }
        };
        setupBox (col.shape, "shape", col.shapeAtt);
        setupBox (col.rate, "rate", col.rateAtt);
        setupBox (col.target, "target", col.targetAtt);
        col.shape.setTooltip ("LFO waveform.");
        col.rate.setTooltip ("Tempo-synced cycle length.");
        col.target.setTooltip (n == 0
            ? "What LFO 1 modulates."
            : "What LFO 2 modulates - including LFO 1's rate and depth, for cascaded motion.");

        col.depth.setSliderStyle (juce::Slider::LinearHorizontal);
        col.depth.setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 15);
        col.depth.setColour (juce::Slider::rotarySliderFillColourId,
                             n == 0 ? juce::Colour (0xffe040fb) : juce::Colour (0xff4fc3f7));
        col.depth.setTooltip ("Modulation amount.");
        addAndMakeVisible (col.depth);
        col.depthAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            state, id ("depth"), col.depth);
    }

    seedLabel.setText ("SEED", juce::dontSendNotification);
    seedLabel.setFont (juce::Font (juce::FontOptions (12.0f)).boldened());
    seedLabel.setColour (juce::Label::textColourId, glitch::palette::textDim);
    addAndMakeVisible (seedLabel);
    seedSlider.setSliderStyle (juce::Slider::IncDecButtons);
    seedSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 38, 20);
    seedSlider.setTooltip ("0 = surprise me. Any other seed makes the DICE and FX rolls "
                           "reproducible - each press advances the same sequence.");
    addAndMakeVisible (seedSlider);
    seedAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        state, "seq_seed", seedSlider);

    static const char* const templateNames[4] = { "stutter", "buildup",
                                                  "halftime wreck", "ambient smear" };
    for (int t = 0; t < 4; ++t)
    {
        templateButtons[t].setButtonText ("T" + juce::String (t + 1));
        templateButtons[t].setTooltip ("Load factory template: " + juce::String (templateNames[t])
                                       + " (overwrites this pattern).");
        templateButtons[t].onClick = [this, t] { processor.loadTemplate (t); };
        addAndMakeVisible (templateButtons[t]);
    }

    startTimerHz (30);
}

void LfoPanel::timerCallback()
{
    repaint (scopeBounds().getSmallestIntegerContainer());
}

juce::Rectangle<float> LfoPanel::scopeBounds() const
{
    return { 8.0f, 134.0f, (float) getWidth() - 16.0f, (float) getHeight() - 134.0f - 34.0f };
}

void LfoPanel::resized()
{
    const int colW = (getWidth() - 24) / 2;
    for (int n = 0; n < 2; ++n)
    {
        auto& col = columns[n];
        const int x = 8 + n * (colW + 8);
        col.shape.setBounds (x, 28, colW, 21);
        col.rate.setBounds (x, 53, colW, 21);
        col.target.setBounds (x, 78, colW, 21);
        col.depth.setBounds (x, 103, colW, 24);
    }

    const int rowY = getHeight() - 28;
    seedLabel.setBounds (8, rowY, 34, 22);
    seedSlider.setBounds (42, rowY, 96, 22);
    for (int t = 0; t < 4; ++t)
        templateButtons[t].setBounds (getWidth() - 8 - (4 - t) * 34 + 2, rowY, 30, 22);
}

void LfoPanel::drawScope (juce::Graphics& g, juce::Rectangle<float> r) const
{
    using namespace glitch::palette;

    // Phosphor bed with one bar of the sequencer's 16ths
    const auto meter = processor.getMeter();
    const int bar = meter.sixteenthsPerBar(), beat = meter.sixteenthsPerBeat();
    g.setColour (juce::Colour (0xff090b0f));
    g.fillRoundedRectangle (r, 5.0f);
    for (int i = 0; i <= bar; ++i)
    {
        const float x = r.getX() + r.getWidth() * (float) i / (float) bar;
        g.setColour (juce::Colours::white.withAlpha (i % beat == 0 ? 0.10f : 0.035f));
        g.fillRect (x, r.getY() + 2.0f, 1.0f, r.getHeight() - 4.0f);
    }
    g.setColour (juce::Colours::white.withAlpha (0.07f));
    g.fillRect (r.getX() + 2.0f, r.getCentreY(), r.getWidth() - 4.0f, 1.0f);

    auto rawI = [&] (const juce::String& id)
    { return (int) std::lround (processor.apvts.getRawParameterValue (id)->load()); };
    auto rawF = [&] (const juce::String& id)
    { return processor.apvts.getRawParameterValue (id)->load(); };

    const double barPhase = (double) processor.getBarPhase();

    struct Cfg { int shape, rate, target; double depth, phaseNow, valueNow, cyclesPerBar; };
    Cfg c[2];
    for (int n = 0; n < 2; ++n)
    {
        const auto p = "lfo" + juce::String (n + 1) + "_";
        c[n] = { rawI (p + "shape"), rawI (p + "rate"), rawI (p + "target"),
                 (double) rawF (p + "depth"), (double) processor.getLfoPhase (n),
                 (double) processor.getLfoValue (n), 0.0 };
        c[n].cyclesPerBar = (double) bar / lfo::stepsPerCycle (c[n].rate, (double) bar);
    }

    // Evaluate both traces across one bar. LFO 2 is closed-form; LFO 1 is
    // integrated so LFO 2's rate-FM warping shows exactly as it sounds.
    constexpr int N = 96;
    float v1[N + 1], v2[N + 1];
    for (int k = 0; k <= N; ++k)
    {
        const double x = (double) k / N;
        if (c[1].shape == lfo::random)
        {
            v2[k] = (float) c[1].valueNow;
            continue;
        }
        double ph = c[1].phaseNow + (x - barPhase) * c[1].cyclesPerBar;
        ph -= std::floor (ph);
        v2[k] = (float) (lfo::shapeValue (c[1].shape, ph, 0.0) * c[1].depth);
    }
    {
        double integral[N + 1];
        integral[0] = 0.0;
        for (int k = 1; k <= N; ++k)
        {
            const double rateFactor = c[1].target == lfo::lfo1Rate ? std::exp2 (2.0 * v2[k - 1]) : 1.0;
            integral[k] = integral[k - 1] + rateFactor * c[0].cyclesPerBar / N;
        }
        const double cursorIndex = juce::jlimit (0.0, (double) N, barPhase * N);
        const int ci = (int) cursorIndex;
        const double cursorIntegral = integral[ci]
            + (ci < N ? (integral[ci + 1] - integral[ci]) * (cursorIndex - ci) : 0.0);
        for (int k = 0; k <= N; ++k)
        {
            if (c[0].shape == lfo::random)
            {
                v1[k] = (float) c[0].valueNow;
                continue;
            }
            const double depthEff = c[1].target == lfo::lfo1Depth
                ? juce::jlimit (0.0, 1.0, c[0].depth * (1.0 + v2[k]))
                : c[0].depth;
            double ph = c[0].phaseNow + integral[k] - cursorIntegral;
            ph -= std::floor (ph);
            v1[k] = (float) (lfo::shapeValue (c[0].shape, ph, 0.0) * depthEff);
        }
    }

    auto toY = [&] (float v) { return r.getCentreY() - v * (r.getHeight() * 0.42f); };
    auto drawTrace = [&] (const float* vals, juce::Colour colour, bool dimmed)
    {
        juce::Path path;
        path.startNewSubPath (r.getX() + 1.0f, toY (vals[0]));
        for (int k = 1; k <= N; ++k)
            path.lineTo (r.getX() + 1.0f + (r.getWidth() - 2.0f) * (float) k / N, toY (vals[k]));

        const float a = dimmed ? 0.30f : 1.0f;
        juce::Path fill (path);
        fill.lineTo (r.getRight() - 1.0f, r.getCentreY());
        fill.lineTo (r.getX() + 1.0f, r.getCentreY());
        fill.closeSubPath();
        g.setColour (colour.withAlpha (0.08f * a));
        g.fillPath (fill);

        using PST = juce::PathStrokeType;
        g.setColour (colour.withAlpha (0.10f * a));
        g.strokePath (path, PST (7.0f, PST::curved, PST::rounded));
        g.setColour (colour.withAlpha (0.30f * a));
        g.strokePath (path, PST (3.2f, PST::curved, PST::rounded));
        g.setColour (colour.withAlpha (0.95f * a));
        g.strokePath (path, PST (1.5f, PST::curved, PST::rounded));
    };

    const auto magenta = juce::Colour (0xffe040fb);
    const auto cyan = juce::Colour (0xff4fc3f7);
    drawTrace (v2, cyan, c[1].target == lfo::off || c[1].depth < 0.001);
    drawTrace (v1, magenta, c[0].target == lfo::off || c[0].depth < 0.001);

    // Beam cursor with glowing crossing dots
    const float cx = r.getX() + 1.0f + (r.getWidth() - 2.0f) * (float) barPhase;
    g.setColour (lamp.withAlpha (0.12f));
    g.fillRect (cx - 3.0f, r.getY() + 2.0f, 6.0f, r.getHeight() - 4.0f);
    g.setColour (lamp.withAlpha (0.75f));
    g.fillRect (cx - 0.5f, r.getY() + 2.0f, 1.0f, r.getHeight() - 4.0f);
    for (int n = 0; n < 2; ++n)
    {
        const auto colour = n == 0 ? magenta : cyan;
        const float y = toY ((float) c[n].valueNow);
        g.setColour (colour.withAlpha (0.30f));
        g.fillEllipse (cx - 5.0f, y - 5.0f, 10.0f, 10.0f);
        g.setColour (colour);
        g.fillEllipse (cx - 2.2f, y - 2.2f, 4.4f, 4.4f);
    }

    // Routing labels
    static const char* const targetNames[] = { "OFF", "CHAOS", "BITS", "C.DRIVE", "C.RATE",
                                               "DLY FB", "DRIVE", "FILTER", "DUTY", "G.RATE",
                                               "MOD", "PITCH", "R.RATE", "STRETCH", "TAPE",
                                               "L1 RATE", "L1 DEPTH" };
    g.setFont (juce::Font (juce::FontOptions (11.0f)).boldened());
    g.setColour (magenta.withAlpha (0.75f));
    g.drawText (juce::String ("1 > ") + targetNames[juce::jlimit (0, 16, c[0].target)],
                (int) r.getX() + 6, (int) r.getY() + 3, 84, 11, juce::Justification::centredLeft);
    g.setColour (cyan.withAlpha (0.75f));
    g.drawText (juce::String ("2 > ") + targetNames[juce::jlimit (0, 16, c[1].target)],
                (int) r.getRight() - 90, (int) r.getY() + 3, 84, 11, juce::Justification::centredRight);
}

void LfoPanel::paint (juce::Graphics& g)
{
    using namespace glitch::palette;
    auto bounds = getLocalBounds().toFloat();
    g.setColour (panel);
    g.fillRoundedRectangle (bounds, 6.0f);
    g.setColour (juce::Colours::white.withAlpha (0.05f));
    g.fillRect (6.0f, 1.0f, bounds.getWidth() - 12.0f, 1.0f);
    g.setColour (cellStroke);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 6.0f, 1.0f);

    const int colW = (getWidth() - 24) / 2;
    g.setFont (juce::Font (juce::FontOptions (13.0f)).boldened());
    g.setColour (juce::Colour (0xffe040fb));
    g.drawText ("LFO 1", 8, 6, colW, 18, juce::Justification::centredLeft);
    g.setColour (juce::Colour (0xff4fc3f7));
    g.drawText (juce::String::fromUTF8 ("LFO 2 \xe2\x80\x94 can drive LFO 1"),
                16 + colW, 6, colW + 60, 18, juce::Justification::centredLeft);

    g.setFont (juce::Font (juce::FontOptions (12.0f)).boldened());
    g.setColour (glitch::palette::textDim);
    g.drawText ("TPL", getWidth() - 8 - 4 * 34 - 30, getHeight() - 28, 26, 22,
                juce::Justification::centredRight);

    drawScope (g, scopeBounds());
}

// ---------------------------------------------------------------------------
// MasterPanel
// ---------------------------------------------------------------------------
MasterPanel::MasterPanel (juce::AudioProcessorValueTreeState& state)
{
    addFader (state, "seq_chaos", "CHAOS", juce::Colour (0xffe040fb),
              "Odds that a step fires a random effect instead of what's drawn.");
    addFader (state, "master_drive", "DRIVE", juce::Colour (0xffff7043),
              "Master saturation drive.");
    addFader (state, "master_drive_mix", "D.MIX", juce::Colour (0xffffab91),
              "Blend of the driven signal.");
    addFader (state, "master_reso", "RESO", juce::Colour (0xffba68c8),
              "Master filter resonance.");
    addFader (state, "master_lowpass", "FILTER", juce::Colour (0xff4fc3f7),
              "Master filter cutoff.");
    addFader (state, "master_filter_mix", "F.MIX", juce::Colour (0xff4dd0e1),
              "Blend of the filtered signal.");
    addFader (state, "seq_declick", "CLICK", juce::Colour (0xffa1887f),
              "De-click time: smooths the joins at step boundaries.");
    addFader (state, "seq_stepenv", "ENV", juce::Colour (0xff90a4ae),
              "Per-step fade-in/fade-out envelope.");

    mixSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    mixSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 15);
    mixSlider.setColour (juce::Slider::rotarySliderFillColourId, glitch::palette::lcd);
    mixSlider.setTooltip ("Global wet/dry: how much GlitchGye replaces the input.");
    addAndMakeVisible (mixSlider);
    mixAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        state, "master_mix", mixSlider);
    mixLabel.setText ("MIX", juce::dontSendNotification);
    mixLabel.setFont (juce::Font (juce::FontOptions (13.0f)).boldened());
    mixLabel.setColour (juce::Label::textColourId,
                        glitch::palette::textDim.interpolatedWith (glitch::palette::lcd, 0.45f));
    addAndMakeVisible (mixLabel);

    volSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    volSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 15);
    volSlider.setColour (juce::Slider::rotarySliderFillColourId, glitch::palette::text);
    volSlider.setTooltip ("Master output volume, after everything else.");
    addAndMakeVisible (volSlider);
    volAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        state, "master_volume", volSlider);
    volLabel.setText ("VOL", juce::dontSendNotification);
    volLabel.setFont (juce::Font (juce::FontOptions (13.0f)).boldened());
    volLabel.setColour (juce::Label::textColourId, glitch::palette::textDim);
    addAndMakeVisible (volLabel);

    if (auto* shapeParam = dynamic_cast<juce::AudioParameterChoice*> (
            state.getParameter ("master_sweep_shape")))
        sweepShapeBox.addItemList (shapeParam->choices, 1);
    sweepShapeBox.setTooltip ("Master filter sweep shape, retriggered every step.");
    addAndMakeVisible (sweepShapeBox);
    sweepShapeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        state, "master_sweep_shape", sweepShapeBox);
    sweepAmtSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    sweepAmtSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    sweepAmtSlider.setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (0xff4fc3f7));
    sweepAmtSlider.setTooltip ("Master sweep range in octaves. Negative sweeps downward.");
    addAndMakeVisible (sweepAmtSlider);
    sweepAmtAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        state, "master_sweep_amt", sweepAmtSlider);
    sweepRowLabel.setText ("SWP", juce::dontSendNotification);
    sweepRowLabel.setFont (juce::Font (juce::FontOptions (13.0f)).boldened());
    sweepRowLabel.setColour (juce::Label::textColourId, glitch::palette::textDim);
    addAndMakeVisible (sweepRowLabel);

    if (auto* typeParam = dynamic_cast<juce::AudioParameterChoice*> (
            state.getParameter ("master_filter_type")))
    {
        filterTypeBox.addItemList (typeParam->choices, 1);
        filterTypeBox.setTooltip ("Master filter topology.");
        addAndMakeVisible (filterTypeBox);
        filterTypeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
            state, "master_filter_type", filterTypeBox);
    }

    bypassButton.setClickingTogglesState (true);
    bypassButton.setTooltip ("True bypass - also automatable from the host.");
    addAndMakeVisible (bypassButton);
    bypassAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        state, "bypass", bypassButton);
}

void MasterPanel::addFader (juce::AudioProcessorValueTreeState& state, const char* paramID,
                            const char* name, juce::Colour colour, const char* tooltip)
{
    auto fader = std::make_unique<Fader>();
    fader->slider.setSliderStyle (juce::Slider::LinearVertical);
    fader->slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 58, 15);
    fader->slider.setColour (juce::Slider::rotarySliderFillColourId, colour);
    fader->slider.setTooltip (tooltip);
    addAndMakeVisible (fader->slider);

    fader->nameLabel.setText (name, juce::dontSendNotification);
    fader->nameLabel.setFont (juce::Font (juce::FontOptions (13.0f)).boldened());
    fader->nameLabel.setColour (juce::Label::textColourId,
                                glitch::palette::textDim.interpolatedWith (colour, 0.45f));
    fader->nameLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (fader->nameLabel);

    fader->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        state, paramID, fader->slider);

    faders.push_back (std::move (fader));
}

void MasterPanel::resized()
{
    const int top = 26;
    const int bypassH = 30;
    const int comboH = 22;
    const int rowStep = 25;
    const int faderW = getWidth() / 4;
    const int bottomZone = bypassH + comboH + rowStep * 3 + 24;
    const int rowH = (getHeight() - top - bottomZone) / 2;
    for (size_t i = 0; i < faders.size(); ++i)
    {
        const int x = ((int) i % 4) * faderW;
        const int y = top + ((int) i / 4) * rowH;
        faders[i]->nameLabel.setBounds (x, y, faderW, 14);
        faders[i]->slider.setBounds (x, y + 16, faderW, rowH - 20);
    }
    int rowY = getHeight() - bottomZone + 2;
    mixLabel.setBounds (8, rowY, 30, 22);
    mixSlider.setBounds (38, rowY, getWidth() - 44, 22);
    rowY += rowStep;
    volLabel.setBounds (8, rowY, 30, 22);
    volSlider.setBounds (38, rowY, getWidth() - 44, 22);
    rowY += rowStep;
    sweepRowLabel.setBounds (8, rowY, 30, 22);
    sweepShapeBox.setBounds (38, rowY, 64, 22);
    sweepAmtSlider.setBounds (106, rowY, getWidth() - 112, 22);
    rowY += rowStep;
    filterTypeBox.setBounds (10, rowY, getWidth() - 20, comboH);
    bypassButton.setBounds (10, getHeight() - bypassH - 6, getWidth() - 20, bypassH);
}

void MasterPanel::paint (juce::Graphics& g)
{
    using namespace glitch::palette;
    auto bounds = getLocalBounds().toFloat();
    g.setColour (panel);
    g.fillRoundedRectangle (bounds, 6.0f);
    g.setColour (juce::Colours::white.withAlpha (0.05f));
    g.fillRect (6.0f, 1.0f, bounds.getWidth() - 12.0f, 1.0f);
    g.setColour (cellStroke);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 6.0f, 1.0f);
    g.setColour (textDim);
    g.setFont (juce::Font (juce::FontOptions (13.5f)).boldened());
    g.drawText ("MASTER", getLocalBounds().removeFromTop (24), juce::Justification::centred);
}

// ---------------------------------------------------------------------------
// AboutOverlay
// ---------------------------------------------------------------------------
AboutOverlay::AboutOverlay()
{
    setComponentID ("aboutOverlay"); // lets the screenshot tool show it headlessly
    setVisible (false);
}

void AboutOverlay::paint (juce::Graphics& g)
{
    using namespace glitch::palette;
    g.fillAll (juce::Colours::black.withAlpha (0.65f));

    auto card = juce::Rectangle<float> (0.0f, 0.0f, 560.0f, 392.0f)
                    .withCentre (getLocalBounds().toFloat().getCentre());
    g.setColour (panel);
    g.fillRoundedRectangle (card, 10.0f);
    g.setColour (glitch::effectColour (3).withAlpha (0.9f));
    g.drawRoundedRectangle (card, 10.0f, 1.5f);

    const int x = (int) card.getX() + 32;
    const int w = (int) card.getWidth() - 64;
    int y = (int) card.getY() + 24;

    const auto titleFont = glitch::logoFont (28.0f);
    juce::GlyphArrangement measure;
    measure.addLineOfText (titleFont, "GLITCH", 0.0f, 0.0f);
    const int glitchW = (int) std::ceil (measure.getBoundingBox (0, -1, true).getWidth());
    g.setFont (titleFont);
    g.setColour (glitch::effectColour (3));
    g.drawText ("GLITCH", x, y, glitchW + 4, 28, juce::Justification::centredLeft);
    g.setColour (text);
    g.drawText ("GYE", x + glitchW, y, 200, 28, juce::Justification::centredLeft);
    g.setFont (juce::Font (juce::FontOptions (13.5f)));
    g.setColour (textDim);
    g.drawText (juce::String ("v") + OPENGLITCH_VERSION
                    + juce::String::fromUTF8 ("  \xc2\xb7  build ") + __DATE__ + " " + __TIME__,
                x, y + 30, w, 14, juce::Justification::centredLeft);
    y += 58;

    auto para = [&] (const juce::String& s, int lines, float size, juce::Colour c)
    {
        g.setFont (juce::Font (juce::FontOptions (size)));
        g.setColour (c);
        g.drawFittedText (s, x, y, w, lines * (int) (size + 4), juce::Justification::topLeft, lines);
        y += lines * (int) (size + 4) + 10;
    };
    auto caption = [&] (const char* s)
    {
        g.setFont (juce::Font (juce::FontOptions (12.5f)).boldened());
        g.setColour (glitch::effectColour (3).withAlpha (0.85f));
        g.drawText (s, x, y, w, 13, juce::Justification::centredLeft);
        y += 17;
    };

    para (juce::String::fromUTF8 ("An independent, GPL-licensed recreation of dblue Glitch 1.3 "
                                  "\xe2\x80\x94 the discontinued freeware by Kieran Foster. Not "
                                  "affiliated with or endorsed by illformed."),
          2, 13.5f, text);

    caption ("CREDITS");
    para ("Original concept and design: Kieran Foster (illformed)\n"
          "DSP graph: Pure Data, compiled by hvcc (the Wasted Audio fork)\n"
          "Plugin wrapper and GUI: JUCE 8\n"
          "Fonts: Rubik Glitch, Space Mono (Google Fonts, OFL)",
          4, 13.0f, textDim);

    caption ("LICENSE");
    para ("GNU General Public License v3. Free software with ABSOLUTELY NO WARRANTY;\n"
          "you may redistribute and modify it under the GPL's terms.",
          2, 13.0f, textDim);

    caption ("HIDDEN MOVES");
    para ("SONG mode: every bar its own glitches; LOOP repeats up to 64 16ths\n"
          "Drag region edges to resize; arrow keys nudge, Delete removes\n"
          "Shift-click a pattern slot to copy the current pattern into it\n"
          "Right-click a region to change its effect, or empty lane to add one\n"
          "MIDI notes 36-51 switch patterns; SEED makes DICE reproducible",
          5, 13.0f, textDim);

    g.setFont (juce::Font (juce::FontOptions (12.0f)));
    g.setColour (textDim.withAlpha (0.7f));
    g.drawText ("click anywhere to close", (int) card.getX(), (int) card.getBottom() - 24,
                (int) card.getWidth(), 14, juce::Justification::centred);
}

// ---------------------------------------------------------------------------
// EditorContent
// ---------------------------------------------------------------------------
namespace
{
bool looksLikeLoopFile (const juce::String& name)
{
    return name.endsWithIgnoreCase (".wav") || name.endsWithIgnoreCase (".flac")
        || name.endsWithIgnoreCase (".aif") || name.endsWithIgnoreCase (".aiff")
        || name.endsWithIgnoreCase (".ogg") || name.endsWithIgnoreCase (".mp3");
}
} // namespace

EditorContent::EditorContent (OpenGlitchAudioProcessor& p)
    : processorRef (p),
      timelineView (p),
      sequencerBar (p),
      effectPanel (p.apvts),
      lfoPanel (p),
      masterPanel (p.apvts)
{
    addAndMakeVisible (timelineView);
    addAndMakeVisible (sequencerBar);
    effectPanel.setComponentID ("effectPanel");
    addAndMakeVisible (effectPanel);
    addAndMakeVisible (lfoPanel);
    addAndMakeVisible (masterPanel);

    timelineView.onEffectTouched = [this] (int fx) { effectPanel.setEffect (fx); };
    sequencerBar.onScroll = [this] (int bars) { timelineView.scrollBy (bars); };

    lcdLabel.setFont (juce::Font (juce::FontOptions (
        juce::Font::getDefaultMonospacedFontName(), 15.0f, juce::Font::plain)));
    lcdLabel.setColour (juce::Label::textColourId, glitch::palette::lcd);
    lcdLabel.setJustificationType (juce::Justification::centred);
    lcdLabel.setTooltip ("Active pattern | playing step | tempo.");
    addAndMakeVisible (lcdLabel);

    clearButton.setTooltip ("Wipe the pattern (in Song mode: the bars on screen).");
    clearButton.onClick = [this] { timelineView.clearAll(); };
    addAndMakeVisible (clearButton);
    const auto roll = [this] (bool fill)
    {
        if (timelineView.isSongMode())
            timelineView.diceVisible (fill);
        else
            processorRef.randomizeActivePattern (fill);
    };
    diceButton.setTooltip ("Roll a random pattern with dry gaps (in Song mode: the bars on screen). "
                           "SEED makes it reproducible.");
    diceButton.onClick = [roll] { roll (false); };
    addAndMakeVisible (diceButton);
    fillDiceButton.setTooltip ("Roll a random pattern with no dry gaps: effects cover the whole "
                               "pattern (in Song mode: the bars on screen). SEED makes it reproducible.");
    fillDiceButton.onClick = [roll] { roll (true); };
    addAndMakeVisible (fillDiceButton);
    fxDiceButton.setTooltip ("Randomize the effect knobs and output strips.");
    fxDiceButton.onClick = [this] { processorRef.randomizeFxKnobs(); };
    addAndMakeVisible (fxDiceButton);
    shiftLeftButton.setTooltip ("Rotate the pattern one step earlier.");
    shiftLeftButton.onClick = [this] { processorRef.shiftActivePattern (-1); };
    addAndMakeVisible (shiftLeftButton);
    shiftRightButton.setTooltip ("Rotate the pattern one step later.");
    shiftRightButton.onClick = [this] { processorRef.shiftActivePattern (1); };
    addAndMakeVisible (shiftRightButton);
    // The plugin's own history of timeline edits; Cmd/Ctrl+Z stays the host's.
    undoButton.setTooltip ("Undo the last timeline edit (drag, DICE, CLEAR, rotate, template, copy).");
    undoButton.onClick = [this] { processorRef.undo(); timelineView.refresh(); };
    addAndMakeVisible (undoButton);
    redoButton.setTooltip ("Redo the timeline edit just undone.");
    redoButton.onClick = [this] { processorRef.redo(); timelineView.refresh(); };
    addAndMakeVisible (redoButton);

    statusLabel.setFont (juce::Font (juce::FontOptions (
        juce::Font::getDefaultMonospacedFontName(), 12.5f, juce::Font::plain)));
    statusLabel.setColour (juce::Label::textColourId, glitch::palette::textDim);
    statusLabel.setTooltip ("Clock source | ticks delivered to the engine | "
                            "how much the engine is changing the audio.");
    addAndMakeVisible (statusLabel);

    // Loop player strip: standalone (and dev tools) only — a host feeds the
    // input everywhere else.
    if (processorRef.loopPlayerAvailable())
    {
        loopOpenButton.setTooltip ("Load a loop file. Or just drop a WAV/FLAC "
                                   "anywhere on the window.");
        loopOpenButton.onClick = [this] { openLoopFileChooser(); };
        addAndMakeVisible (loopOpenButton);

        loopPlayButton.setClickingTogglesState (true);
        loopPlayButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff2e7d32));
        loopPlayButton.setTooltip ("Loop the loaded file through the engine.");
        loopPlayButton.onClick = [this]
        {
            processorRef.setLoopPlaying (loopPlayButton.getToggleState());
            refreshLoopStrip();
        };
        addAndMakeVisible (loopPlayButton);

        loopNameLabel.setFont (juce::Font (juce::FontOptions (12.5f)));
        loopNameLabel.setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (loopNameLabel);
        refreshLoopStrip();
    }

    addChildComponent (about); // last child: sits above everything when shown

    startTimerHz (30);
    timerCallback(); // seed the LCD before the first tick
}

void EditorContent::refreshLoopStrip()
{
    if (! processorRef.loopPlayerAvailable())
        return;
    const bool hasFile = processorRef.hasLoopFile();
    const bool playing = hasFile && processorRef.isLoopPlaying();
    loopPlayButton.setEnabled (hasFile);
    loopPlayButton.setToggleState (playing, juce::dontSendNotification);
    loopPlayButton.setButtonText (playing ? "STOP" : "PLAY");
    loopNameLabel.setText (hasFile ? processorRef.getLoopFileName()
                                   : juce::String ("drop a wav / flac"),
                           juce::dontSendNotification);
    loopNameLabel.setColour (juce::Label::textColourId,
                             hasFile ? glitch::palette::lcd : glitch::palette::textDim);
}

void EditorContent::loadLoopFileIntoPlayer (const juce::File& file)
{
    const auto error = processorRef.loadLoopFile (file);
    if (error.isNotEmpty())
    {
        loopNameLabel.setText (error, juce::dontSendNotification);
        loopNameLabel.setColour (juce::Label::textColourId, juce::Colour (0xffef5350));
        return;
    }
    refreshLoopStrip();
}

void EditorContent::openLoopFileChooser()
{
    loopChooser = std::make_unique<juce::FileChooser> (
        "Load a loop", juce::File(), "*.wav;*.flac;*.aif;*.aiff;*.ogg;*.mp3");
    loopChooser->launchAsync (juce::FileBrowserComponent::openMode
                                  | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& chooser)
                              {
                                  if (chooser.getResult().existsAsFile())
                                      loadLoopFileIntoPlayer (chooser.getResult());
                              });
}

bool EditorContent::isInterestedInFileDrag (const juce::StringArray& files)
{
    if (! processorRef.loopPlayerAvailable())
        return false;
    for (const auto& f : files)
        if (looksLikeLoopFile (f))
            return true;
    return false;
}

void EditorContent::fileDragEnter (const juce::StringArray&, int, int)
{
    fileDragActive = true;
    repaint();
}

void EditorContent::fileDragExit (const juce::StringArray&)
{
    fileDragActive = false;
    repaint();
}

void EditorContent::filesDropped (const juce::StringArray& files, int, int)
{
    fileDragActive = false;
    repaint();
    for (const auto& f : files)
    {
        if (looksLikeLoopFile (f))
        {
            loadLoopFileIntoPlayer (juce::File (f));
            break;
        }
    }
}

void EditorContent::mouseDown (const juce::MouseEvent& e)
{
    if (logoBounds().contains (e.getPosition()))
        about.setVisible (true);
}

void EditorContent::mouseMove (const juce::MouseEvent& e)
{
    setMouseCursor (logoBounds().contains (e.getPosition())
                        ? juce::MouseCursor::PointingHandCursor
                        : juce::MouseCursor::NormalCursor);
}

juce::String EditorContent::getTooltip()
{
    return logoBounds().contains (getMouseXYRelative())
               ? juce::String ("About GlitchGye: version, credits, license, hidden moves.")
               : juce::String();
}

void EditorContent::timerCallback()
{
    timelineView.refresh();
    sequencerBar.refresh();
    const bool songMode = timelineView.isSongMode();
    shiftLeftButton.setEnabled (! songMode); // rotating is a loop idea
    shiftRightButton.setEnabled (! songMode);
    undoButton.setEnabled (processorRef.canUndo());
    redoButton.setEnabled (processorRef.canRedo());
    repaint (18, 8, 380, 44);                          // reactive logo glow
    repaint (lcdLabel.getBounds().expanded (6, 5));    // LCD waveform

    const int step = processorRef.getCurrentStep();
    juce::String stepText ("STOPPED");
    if (step >= 0)
    {
        const auto meter = processorRef.getMeter();
        const int bar = meter.sixteenthsPerBar(), beat = meter.sixteenthsPerBeat();
        stepText = songMode ? juce::String::formatted ("BAR %d.%d", step / bar + 1, step % bar / beat + 1)
                            : juce::String::formatted ("STEP %02d", step + 1);
    }
    const auto pattern = songMode ? juce::String ("SONG") : juce::String (processorRef.getActivePattern() + 1);
    lcdLabel.setText (pattern + " | " + stepText + " | "
                          + juce::String (processorRef.getDisplayBpm(), 1) + " BPM",
                      juce::dontSendNotification);

    static const char* const modes[] = { "no audio yet", "standalone clock",
                                         "host timeline: stopped", "host timeline: PLAYING" };
    statusLabel.setText (juce::String (modes[processorRef.getTransportMode() + 1])
                             + " | ticks " + juce::String (processorRef.getTickCount())
                             + " | fx " + juce::String ((int) std::round (
                                   processorRef.getWetActivity() * 100.0f)) + "%",
                         juce::dontSendNotification);
}

void EditorContent::paint (juce::Graphics& g)
{
    using namespace glitch::palette;
    juce::ColourGradient chassis (juce::Colour (0xff1c2027), 0.0f, 0.0f,
                                  juce::Colour (0xff111318), 0.0f, (float) getHeight(), false);
    g.setGradientFill (chassis);
    g.fillAll();

    const auto titleFont = glitch::logoFont (30.0f);
    juce::GlyphArrangement measure;
    measure.addLineOfText (titleFont, "GLITCH", 0.0f, 0.0f);
    const int glitchWidth = (int) std::ceil (measure.getBoundingBox (0, -1, true).getWidth());

    g.setFont (titleFont);
    const auto brand = glitch::effectColour (3); // the retrigger amber is the brand
    const float heat = juce::jlimit (0.0f, 1.0f, processorRef.getWetActivity() * 1.4f);
    if (heat > 0.03f) // the logo runs hot with the engine
    {
        g.setColour (brand.withAlpha (0.16f * heat));
        for (int dx = -2; dx <= 2; dx += 2)
            for (int dy = -1; dy <= 1; dy += 2)
                g.drawText ("GLITCH", 20 + dx, 12 + dy, glitchWidth + 4, 30,
                            juce::Justification::centredLeft);
    }
    g.setColour (brand.interpolatedWith (juce::Colours::white, 0.25f * heat));
    g.drawText ("GLITCH", 20, 12, glitchWidth + 4, 30, juce::Justification::centredLeft);
    g.setColour (text);
    g.drawText ("GYE", 20 + glitchWidth, 12, 200, 30, juce::Justification::centredLeft);

    g.setColour (textDim);
    g.setFont (juce::Font (juce::FontOptions (13.5f)));
    g.drawText (juce::String ("v") + OPENGLITCH_VERSION
                    + juce::String::fromUTF8 ("  \xc2\xb7  dblue Glitch 1.3 tribute")
                    + "  |  build " + __DATE__ + " "
                    + juce::String (__TIME__).dropLastCharacters (3),
                22, 40, 446, 16, juce::Justification::centredLeft);

    // LCD bezel with a scrolling output-amplitude trace and CRT scanlines
    const auto bezel = lcdLabel.getBounds().toFloat().expanded (4.0f, 3.0f);
    g.setColour (juce::Colour (0xff0d1f16));
    g.fillRoundedRectangle (bezel, 4.0f);
    {
        const int points = 104;
        const int head = processorRef.getOutputPeakIndex();
        g.setColour (lcd.withAlpha (0.30f));
        for (int i = 0; i < points; ++i)
        {
            const float peak = juce::jlimit (0.0f, 1.0f,
                processorRef.getOutputPeak (head - points + i) * 1.2f);
            const float px = bezel.getX() + 4.0f + (bezel.getWidth() - 8.0f) * (float) i / (points - 1);
            const float ph = juce::jmax (0.6f, (bezel.getHeight() - 8.0f) * 0.5f * peak);
            g.fillRect (px, bezel.getCentreY() - ph, 1.4f, ph * 2.0f);
        }
        g.setColour (juce::Colours::black.withAlpha (0.16f));
        for (float sy = bezel.getY() + 2.5f; sy < bezel.getBottom() - 2.0f; sy += 3.0f)
            g.fillRect (bezel.getX() + 2.0f, sy, bezel.getWidth() - 4.0f, 1.0f);
    }
    g.setColour (lcd.withAlpha (0.25f));
    g.drawRoundedRectangle (bezel, 4.0f, 1.0f);
}

void EditorContent::paintOverChildren (juce::Graphics& g)
{
    if (! fileDragActive)
        return;
    using namespace glitch::palette;
    g.setColour (lcd.withAlpha (0.08f));
    g.fillAll();
    g.setColour (lcd.withAlpha (0.85f));
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (4.0f), 8.0f, 2.5f);
    g.setColour (lcd);
    g.setFont (juce::Font (juce::FontOptions (24.0f)).boldened());
    g.drawText ("DROP TO LOOP IT THROUGH THE ENGINE", getLocalBounds(),
                juce::Justification::centred);
}

void HistoryButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    auto& lf = getLookAndFeel();
    lf.drawButtonBackground (g, *this, findColour (juce::TextButton::buttonColourId), highlighted, down);

    // A hook arrow: an arc over the top, its head pointing back down-left
    // (undo) or down-right (redo).
    const auto b = getLocalBounds().toFloat().reduced (getWidth() * 0.26f, getHeight() * 0.28f);
    const float r = b.getWidth() * 0.5f;
    const auto c = juce::Point<float> (b.getCentreX(), b.getCentreY() + r * 0.35f);
    juce::Path arc;
    arc.addCentredArc (c.x, c.y, r, r, 0.0f, -juce::MathConstants<float>::halfPi * 1.0f,
                       juce::MathConstants<float>::halfPi * 1.0f, true);
    const auto tip = juce::Point<float> (c.x - r, c.y); // the arc's left end
    juce::Path head;
    head.startNewSubPath (tip.translated (-r * 0.45f, -r * 0.45f));
    head.lineTo (tip);
    head.lineTo (tip.translated (r * 0.55f, -r * 0.3f));
    if (redo)
    {
        const auto flip = juce::AffineTransform::scale (-1.0f, 1.0f, c.x, c.y);
        arc.applyTransform (flip);
        head.applyTransform (flip);
    }
    auto colour = findColour (juce::TextButton::textColourOffId);
    if (! isEnabled())
        colour = colour.withMultipliedAlpha (0.35f);
    g.setColour (colour);
    const juce::PathStrokeType stroke (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    g.strokePath (arc, stroke);
    g.strokePath (head, stroke);
}

void DiceButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    getLookAndFeel().drawButtonBackground (g, *this, findColour (juce::TextButton::buttonColourId), highlighted, down);

    // The die: a rounded square outline with the six face's two columns of three.
    const float side = juce::jmin (getWidth(), getHeight()) * 0.62f;
    const auto face = juce::Rectangle<float> (side, side).withCentre (getLocalBounds().toFloat().getCentre());
    auto colour = pips;
    if (! isEnabled())
        colour = colour.withMultipliedAlpha (0.35f);
    else if (! highlighted && ! down)
        colour = colour.withMultipliedAlpha (0.85f);
    g.setColour (colour);
    g.drawRoundedRectangle (face, side * 0.2f, 1.4f);
    const float dot = side * 0.18f;
    for (float fx : { 0.3f, 0.7f })
        for (float fy : { 0.24f, 0.5f, 0.76f })
            g.fillEllipse (juce::Rectangle<float> (dot, dot).withCentre ({ face.getX() + side * fx, face.getY() + side * fy }));
}

void EditorContent::resized()
{
    const int margin = 18;
    const int headerH = 64;
    const int masterW = 156;

    const int masterX = getWidth() - margin - masterW;
    masterPanel.setBounds (masterX, headerH + 14, masterW, getHeight() - headerH - 14 - margin);

    const int matrixRight = masterX - 14;
    timelineView.setBounds (margin, headerH + 14, matrixRight - margin, 300);

    sequencerBar.setBounds (margin, timelineView.getBottom() + 8, matrixRight - margin, 30);

    const int bottomY = sequencerBar.getBottom() + 8;
    const int bottomH = getHeight() - bottomY - margin;
    effectPanel.setBounds (margin, bottomY, 380, bottomH);
    lfoPanel.setBounds (margin + 390, bottomY, matrixRight - margin - 390, bottomH);

    const int lcdX = getWidth() - margin - 220;
    lcdLabel.setBounds (lcdX, 20, 214, 26);
    clearButton.setBounds (lcdX - 66, 20, 58, 26);
    fxDiceButton.setBounds (lcdX - 66 - 44, 20, 40, 26);
    fillDiceButton.setBounds (lcdX - 66 - 44 - 30, 20, 26, 26);
    diceButton.setBounds (lcdX - 66 - 44 - 58, 20, 26, 26);
    shiftRightButton.setBounds (lcdX - 66 - 44 - 58 - 32, 20, 28, 26);
    shiftLeftButton.setBounds (lcdX - 66 - 44 - 58 - 32 - 30, 20, 28, 26);
    redoButton.setBounds (shiftLeftButton.getX() - 8 - 28, 20, 28, 26);
    undoButton.setBounds (redoButton.getX() - 30, 20, 28, 26);
    statusLabel.setBounds (getWidth() - margin - 300, 48, 294, 13);

    // Loop strip lives in the free header band between the logo and buttons.
    loopOpenButton.setBounds (222, 16, 46, 24);
    loopPlayButton.setBounds (272, 16, 46, 24);
    loopNameLabel.setBounds (322, 16, undoButton.getX() - 8 - 322, 24);

    about.setBounds (getLocalBounds());
}

// ---------------------------------------------------------------------------
// Editor — hosts the content behind a single aspect-locked scale transform
// ---------------------------------------------------------------------------
OpenGlitchAudioProcessorEditor::OpenGlitchAudioProcessorEditor (OpenGlitchAudioProcessor& p)
    : juce::AudioProcessorEditor (&p),
      processorRef (p),
      content (p)
{
    setLookAndFeel (&lookAndFeel);
    // Font resolution goes through the process-wide default LookAndFeel, not
    // the component-local one, so the embedded Space Mono only takes effect
    // as the default. Scoped to this plugin's own JUCE instance.
    juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);

    // Read the remembered scale before the resize machinery runs: installing
    // the limits clamps the still-0x0 bounds, which fires resized() and would
    // overwrite the stored value with the clamped minimum.
    const double scale = juce::jlimit (0.5, 2.5,
        processorRef.getEditorScale());

    addAndMakeVisible (content);
    content.setBounds (0, 0, EditorContent::baseWidth, EditorContent::baseHeight);

    // Resize corner + host resizing, locked to the 940x700 aspect, driving
    // one global scale factor (50%..250%) remembered in the plugin state.
    setResizable (true, true);
    setResizeLimits (EditorContent::baseWidth / 2, EditorContent::baseHeight / 2,
                     EditorContent::baseWidth * 5 / 2, EditorContent::baseHeight * 5 / 2);
    getConstrainer()->setFixedAspectRatio ((double) EditorContent::baseWidth
                                           / (double) EditorContent::baseHeight);

    setSize (juce::roundToInt (EditorContent::baseWidth * scale),
             juce::roundToInt (EditorContent::baseHeight * scale));
}

OpenGlitchAudioProcessorEditor::~OpenGlitchAudioProcessorEditor()
{
    if (&juce::LookAndFeel::getDefaultLookAndFeel() == &lookAndFeel)
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
}

void OpenGlitchAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (glitch::palette::bg); // only shows in 1px rounding slivers
}

void OpenGlitchAudioProcessorEditor::resized()
{
    const double scale = (double) getWidth() / (double) EditorContent::baseWidth;
    content.setTransform (juce::AffineTransform::scale ((float) scale));
    processorRef.setEditorScale (scale);
}
