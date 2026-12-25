#pragma once

#include <array>
#include <vector>

#include "PluginProcessor.h"

namespace glitch
{
// The visual identity: dark chassis, one signature neon per effect, used
// consistently in the grid, the panel titles and the knobs.
namespace palette
{
    const juce::Colour bg         { 0xff17191d };
    const juce::Colour panel      { 0xff1f2329 };
    const juce::Colour cellOff    { 0xff272c34 };
    const juce::Colour cellStroke { 0xff101216 };
    const juce::Colour text       { 0xffd8dce4 };
    const juce::Colour textDim    { 0xff7b8290 };
    const juce::Colour lcd        { 0xff7cffb0 };
    const juce::Colour lamp       { 0xffffb74d };
}

juce::Colour effectColour (int effectIndex); // 0 = dry, 1..9 = effects
const char* effectName (int effectIndex);
juce::Font logoFont (float height); // Rubik Glitch, embedded
} // namespace glitch

class OpenGlitchLookAndFeel : public juce::LookAndFeel_V4
{
public:
    OpenGlitchLookAndFeel();

    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override; // Space Mono everywhere

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPosProportional, float rotaryStartAngle,
                           float rotaryEndAngle, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPos, float minSliderPos, float maxSliderPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;
};

// The timeline's editing model: pure functions over region lists (ticks;
// see Regions.h), so gestures are testable without a mouse. Every edit
// returns the new list. Inserting overwrites whatever it lands on:
// overlapped regions are trimmed, and the part past the inserted one
// survives as its own region.
namespace timeline
{
    using glitch::Region;
    using Regions = glitch::RegionList;

    // What an edit may do: how far the lane reaches, the loop length regions
    // wrap at (0 for the song, which doesn't), and each effect's longest
    // region (0 = no limit).
    struct Limits
    {
        std::int32_t size = 0;
        std::int32_t wrapLength = 0;
        std::array<std::int32_t, 10> maxLength {};

        std::int32_t longest (int effect) const noexcept
        {
            const auto most = maxLength[(size_t) juce::jlimit (0, 9, effect)];
            return most > 0 ? most : size;
        }
    };

    int regionAt (const Regions& regions, std::int64_t tick); // index covering tick, or -1

    Regions inserted (const Regions& rs, const Limits& limits, Region region);
    Regions drawn (const Regions& rs, const Limits& limits, int effect, std::int32_t from, std::int32_t to);
    Regions dropped (const Regions& rs, const Limits& limits, int effect, std::int32_t start, std::int32_t length); // recolours a hit region
    Regions moved (const Regions& rs, const Limits& limits, std::int32_t regionTick, std::int32_t newStart);
    Regions resized (const Regions& rs, const Limits& limits, std::int32_t regionTick, std::int32_t newStart, std::int32_t newEnd);
    Regions removed (const Regions& rs, const Limits& limits, std::int32_t regionTick);
    Regions recoloured (const Regions& rs, const Limits& limits, std::int32_t regionTick, int effect);

    // Snapping a position (ticks) to the grid: the grid cell it falls in, or
    // the nearest grid line. With a bar length (ticks), the grid restarts at
    // every bar line, so a 1/4 grid in 7/8 still lands on each downbeat; the
    // last cell of such a bar is the shorter remainder.
    std::int32_t snapDown (double tick, int snapTicks, int barTicks = 0);
    std::int32_t snapNearest (double tick, int snapTicks, int barTicks = 0);

    // A length as music and time, e.g. "3/32 · 94 ms": whole bars of the
    // meter, then the rest as a fraction of a whole note ("1 bar + 1/8").
    juce::String lengthLabel (std::int32_t ticks, double bpm, int sixteenthsPerBar = 16);
} // namespace timeline

// The glitch timeline. A palette of the nine effects sits above one lane,
// under a bar.beat ruler (with the time at each bar), with the live waveform
// passing through the engine behind coloured effect regions. Edits snap to
// the chosen grid: 1/16, 1/32 or 1/16 triplets.
//   Loop mode: the lane is the repeating pattern (1-4 bars, zoomed to fit).
//   Song mode: the lane is a window onto the whole song (1, 2 or 4 bars on
//   screen, scrolled with the wheel or the overview strip, or following the
//   playhead); every effect sounds once, where it was placed.
// The lane runs in real time: with swing on, the off-beat 16th lines and
// everything placed on them are drawn where they sound, late.
// Gestures:
//   drag a palette chip onto the lane   drop that effect on the grid
//   click-drag on empty lane            draw the selected effect
//   drag a region / its edges           move / resize it
//   double-click, right-click, Delete   remove (right-click also recolours)
class GlitchTimeline : public juce::Component,
                       public juce::TooltipClient
{
public:
    explicit GlitchTimeline (OpenGlitchAudioProcessor& proc);
    ~GlitchTimeline() override;

    juce::String getTooltip() override;

    // Called whenever an effect is picked (palette chip or region), so the
    // knob panel can follow.
    std::function<void (int effectIndex)> onEffectTouched;

    void refresh();     // editor timer: playhead, follow, waveform, song sync
    void clearAll();    // Loop: the whole pattern. Song: the bars on screen.
    void diceVisible (bool fill = false); // Song: roll the bars on screen.
    bool isSongMode() const noexcept { return songMode; }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;

    // Edits (public for tests), in ticks: positions in the pattern in Loop
    // mode, song positions in Song mode. A region is named by any tick in it.
    void dropEffect (int effect, int tick);  // a grid cell of it at tick (or recolour the region there)
    void drawRegion (int effect, int fromTick, int toTick); // [from, to)
    void moveRegion (int regionTick, int newStart);
    void resizeRegion (int regionTick, int newStart, int newEnd);
    void removeRegion (int regionTick);
    void recolourRegion (int regionTick, int effect);
    const timeline::Regions& currentRegions() const noexcept { return songMode ? songRegions : loopRegions; }

    int getSelectedEffect() const noexcept { return brush; }
    void selectEffect (int effect);
    glitch::Snap getSnap() const noexcept { return snap; }
    void setSnap (glitch::Snap newSnap);

    // The window on screen, in 16ths.
    int viewStart() const noexcept;
    int viewCells() const noexcept;
    void scrollToBar (int bar); // Song mode; a user scroll also turns Follow off
    void scrollBy (int bars);   // Song mode, by hand (the sequencer bar's arrows): Follow off

    // Layout, in local coordinates.
    juce::Rectangle<float> paletteBounds() const;
    juce::Rectangle<float> chipBounds (int effect) const;
    juce::Rectangle<float> snapBounds() const;
    juce::Rectangle<float> meterBounds() const;
    juce::Rectangle<float> rulerBounds() const;
    juce::Rectangle<float> laneBounds() const;
    juce::Rectangle<float> overviewBounds() const; // Song mode only
    float cellX (double cell) const;   // x of a moment (16ths, as heard)
    float tickX (double tick) const;   // x of a stored position (ticks), swing applied
    double tickAt (float x) const;     // stored position (ticks) under x, in the window

private:
    enum class Drag { none, draw, move, resizeStart, resizeEnd, chip, overview };
    enum class Edge { none, start, end };

    std::int32_t wrapLength() const noexcept; // ticks; 0 in Song mode
    timeline::Limits limits() const;
    int snapSize() const noexcept { return glitch::snapTicks (snap); } // where edges land (1 tick when Off)
    // With snap Off edges land anywhere, so lengths need their own sizes:
    // a dropped chip or a click makes a 1/16, a resize stops at 1/64, and
    // the arrow keys nudge by 1/64. Otherwise all three are the snap unit.
    bool snapOff() const noexcept { return snap == glitch::Snap::off; }
    int newRegionLength() const noexcept { return snapOff() ? glitch::ticksPerSixteenth : snapSize(); }
    int shortestResize() const noexcept { return snapOff() ? glitch::ticksPerSixteenth / 4 : snapSize(); }
    int nudgeStep() const noexcept { return snapOff() ? glitch::ticksPerSixteenth / 4 : snapSize(); }
    int contentEnd() const noexcept; // 16ths past this never play (loop length / song end)
    bool isPastSongLimit() const noexcept // playhead beyond the last bar Song mode can hold
    {
        return songMode && songPos >= (double) OpenGlitchAudioProcessor::songCells;
    }
    long long songIndexOf (int cell) const noexcept; // song 16th shown at a cell (ruler, grid)
    double swungCell (double cell) const noexcept;   // stored 16th -> where it sounds
    double unswungCell (double cell) const noexcept; // and back
    void syncFromProcessor(); // re-read both arrangements if the processor's changed
    void userScroll (int bar);

    std::int32_t moveLimit (std::int32_t length) const noexcept; // last start a moved region may take
    std::int32_t unitAt (float x) const;     // start of the grid cell under x
    std::int32_t boundaryAt (float x) const; // nearest grid line under x
    int effectChipAt (juce::Point<float>) const;
    int regionIndexAt (juce::Point<float>, Edge& edge) const;
    void commit (const timeline::Regions& next);
    void showRegionMenu (int regionTick);
    void showSnapMenu();
    void showMeterMenu();
    void paintPalette (juce::Graphics&);
    void paintRuler (juce::Graphics&, double playCell);
    void paintLane (juce::Graphics&, double playCell);
    void paintOverview (juce::Graphics&);
    juce::String positionLabel (long long sixteenth, bool withSixteenth) const;

    OpenGlitchAudioProcessor& processor;
    timeline::Regions loopRegions, songRegions; // the processor's, as last read
    int syncedVersion = -1;
    std::unique_ptr<juce::ParameterAttachment> lengthAttachment, modeAttachment;
    bool songMode = false;
    int patternLength = 16;
    glitch::Snap snap = glitch::Snap::sixteenth;
    glitch::Meter meter;                   // the processor's, read every frame
    int barLen = 16, beatLen = 4;          // 16ths per bar / beat in that meter
    double swing = 0.0;
    std::atomic<float>* swingRaw = nullptr;

    // Song view (mirrors the processor's saved view settings).
    int zoomBars = 1, scrollBar = 0, songBars = 32;
    bool follow = true;
    float wheelAccum = 0.0f;

    int brush = 3;               // selected effect: chip highlight, draw colour, knob panel
    std::int32_t selectedStart = -1; // start tick of the selected region, -1 = none
    int playStep = -1;           // engine's sounding 16th (honours swing and chaos)
    double songPos = -1.0;       // continuous song 16th, -1 = stopped
    long long cycleStart = 0;    // song 16th where the current loop pass began
    std::int32_t flashTick = -1; // most recent trigger, flared briefly
    float flashAmount = 0.0f;

    Drag drag = Drag::none;
    timeline::Regions dragOrigin;
    bool undoGestureOpen = false; // a draw/move/resize drag: one undo step
    void endUndoGesture();
    std::int32_t dragRegionStart = -1, dragRegionEnd = -1, dragAnchor = 0;
    double dragGrabTick = 0.0;
    int chipDragEffect = 0;
    juce::Point<float> mousePos { -1.0f, -1.0f };
    bool mouseInside = false;

    static constexpr juce::uint32 tipHoldOffMs = 900;
    juce::uint32 lastMouseActivityMs = 0;
};

// Strip below the timeline. Left: the LOOP / SONG switch. In Loop mode the
// pattern banks 1..16 (click to switch, shift-click to copy the current
// pattern there) and the pattern Length (up to 4 bars). In Song mode, left to
// right: Follow, the scroll arrows, the zoom (1, 2 or 4 bars) and the song
// length in bars. Swing on the right in both.
class SequencerBar : public juce::Component,
                     public juce::TooltipClient
{
public:
    explicit SequencerBar (OpenGlitchAudioProcessor& proc);

    juce::String getTooltip() override;

    // Song mode's arrows: -1 / +1 bar (a page with shift). The editor routes it to the
    // timeline, which owns the scroll position.
    std::function<void (int bars)> onScroll;

    void refresh(); // editor timer: picks up mode / view changes made elsewhere

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    juce::Rectangle<float> slotBounds (int slot) const;
    juce::Rectangle<float> modeBounds (int mode) const;  // 0 Loop, 1 Song
    juce::Rectangle<float> zoomBounds (int index) const; // 1, 2, 4 bars
    juce::Rectangle<float> followBounds() const;
    juce::Rectangle<float> arrowBounds (int dir) const; // -1 left, +1 right
    bool canScroll (int dir) const;
    void updateVisibility();

    OpenGlitchAudioProcessor& processor;
    std::unique_ptr<juce::ParameterAttachment> patternAttachment, modeAttachment;
    int activeSlot = 0;
    bool songMode = false, follow = true;
    int zoom = 1, scroll = 0, bars = 32, maxBars = 1024;
    juce::Slider lengthSlider, swingSlider, barsSlider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> lengthAttachment,
        swingAttachment;
};

// The Glitch 2 Gater's step levels: one bar per step, drag to draw.
class GateStepsView : public juce::Component,
                      public juce::SettableTooltipClient
{
public:
    explicit GateStepsView (juce::AudioProcessorValueTreeState& state);

    void setColour (juce::Colour c) { colour = c; repaint(); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    void setFrom (juce::Point<float>);

    juce::Colour colour;
    int steps = 8;
    std::array<float, glitch2::maxGateSteps> levels {};
    std::array<bool, glitch2::maxGateSteps> touched {}; // gestures open in this drag
    std::vector<std::unique_ptr<juce::ParameterAttachment>> attachments;
    std::unique_ptr<juce::ParameterAttachment> stepsAttachment;
};

// A chain link that lights up in the effect's colour while it's on.
class LinkButton : public juce::Button
{
public:
    LinkButton() : juce::Button ("Link") {}
    void setColour (juce::Colour c) { colour = c; repaint(); }
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;

private:
    juce::Colour colour;
};

// Bottom panel: swaps to show the knobs of whichever effect was last touched.
class EffectPanel : public juce::Component
{
public:
    explicit EffectPanel (juce::AudioProcessorValueTreeState& state);

    void setEffect (int effectIndex);
    int getEffect() const noexcept { return currentEffect; }

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Knob
    {
        juce::Slider slider;
        juce::Label nameLabel;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    Knob* addKnob (juce::AudioProcessorValueTreeState& state, const char* paramID,
                   const char* name, const char* tooltip);

    juce::AudioProcessorValueTreeState& stateRef;
    std::vector<std::unique_ptr<Knob>> knobs;
    std::array<std::vector<Knob*>, 10> knobsForEffect;

    // The A/B switch between the two versions of the shown effect, and the
    // Glitch 2 version's own controls. Selectors sit after the knobs.
    struct Selector
    {
        juce::ComboBox box;
        juce::Label nameLabel;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> attachment;
    };
    Selector* addSelector (const char* paramID, const char* name, const char* tooltip);
    void chooseVersion (bool useGlitch2);
    void showVersion (bool isGlitch2);
    std::array<std::vector<Knob*>, 10> knobsForGlitch2;
    std::array<Selector*, 10> selectorForGlitch2 {};
    std::vector<std::unique_ptr<Selector>> selectors;
    GateStepsView gateSteps;
    juce::TextButton glitch2Button { "GLITCH 2" }, openGlitchButton { "OPENGLITCH" };
    std::unique_ptr<juce::ParameterAttachment> versionAttachment;

    // Controls that are only needed now and then sit behind the MORE button,
    // which swaps them in for the main ones.
    std::array<std::vector<Knob*>, 10> moreKnobs;
    juce::TextButton moreButton { "MORE" };
    bool showingMore = false;
    const std::vector<Knob*>& shownKnobs() const;

    // The Reverser's there-and-back switch.
    juce::TextButton bounceButton { "BOUNCE" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bounceAttachment;

    // Ties the Retrigger's FINAL length to its INITIAL one. Moving FINAL
    // on its own breaks the link.
    LinkButton linkButton;
    std::unique_ptr<juce::ParameterAttachment> retrigStartAttachment, retrigEndAttachment, retrigLinkAttachment;
    float retrigStart = 0.0f, retrigEnd = 0.0f;
    bool retrigLinked = false;

    // Grays out knobs that do nothing at another parameter's current value.
    void grayOutUnless (const char* paramID, std::vector<Knob*> dependents, std::function<bool (float)> used);
    std::vector<std::unique_ptr<juce::ParameterAttachment>> grayOutAttachments;
    bool showingGlitch2 = true;
    juce::Label title, blurb;

    // Per-effect output strip: rebinds to the selected effect's fxN_* params.
    juce::Label outCaption;
    juce::ComboBox outModeBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> outModeAttachment;
    struct OutKnob
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };
    static constexpr int numOutKnobs = 5;
    OutKnob outKnobs[numOutKnobs]; // freq, pan, mix, gain, sweep amount
    juce::ComboBox sweepBox;
    juce::Label sweepLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> sweepAttachment;

    int currentEffect = 3;
};

// Two tempo-synced LFOs with a live modulation scope. LFO 2's target list
// includes LFO 1's rate and depth for cascaded, derivative modulation — and
// the scope integrates the real coupled math, so the warping is visible.
// Below the scope: the Seed control and the four factory template buttons.
class LfoPanel : public juce::Component,
                 private juce::Timer
{
public:
    explicit LfoPanel (OpenGlitchAudioProcessor& proc);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    juce::Rectangle<float> scopeBounds() const;
    void drawScope (juce::Graphics&, juce::Rectangle<float>) const;

    OpenGlitchAudioProcessor& processor;
    struct Column
    {
        juce::ComboBox shape, rate, target;
        juce::Slider depth;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> shapeAtt,
            rateAtt, targetAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> depthAtt;
    };
    Column columns[2];
    juce::Label seedLabel;
    juce::Slider seedSlider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> seedAttachment;
    juce::TextButton templateButtons[4];
};

// Right-hand strip: chaos + master chain, and the bypass switch.
class MasterPanel : public juce::Component
{
public:
    explicit MasterPanel (juce::AudioProcessorValueTreeState& state);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Fader
    {
        juce::Slider slider;
        juce::Label nameLabel;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    void addFader (juce::AudioProcessorValueTreeState& state, const char* paramID,
                   const char* name, juce::Colour colour, const char* tooltip);

    std::vector<std::unique_ptr<Fader>> faders;
    juce::Slider mixSlider, volSlider, sweepAmtSlider;
    juce::Label mixLabel, volLabel, sweepRowLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> mixAttachment,
        volAttachment, sweepAmtAttachment;
    juce::ComboBox filterTypeBox, sweepShapeBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> sweepShapeAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> filterTypeAttachment;
    juce::TextButton bypassButton { "BYPASS" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAttachment;
};

// Full-surface scrim + credits card, opened by clicking the logo. Any click
// dismisses it.
// The header's UNDO / REDO buttons: a TextButton's background with a curved
// arrow drawn on it (the fonts have no arrow glyphs), mirrored for redo.
class HistoryButton : public juce::Button
{
public:
    explicit HistoryButton (bool isRedo) : juce::Button (isRedo ? "REDO" : "UNDO"), redo (isRedo) {}
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;

private:
    bool redo;
};

// The dice buttons: a die's six face drawn in the button. The pips' colour
// tells the two rolls apart.
class DiceButton : public juce::Button
{
public:
    DiceButton (const juce::String& name, juce::Colour pipColour) : juce::Button (name), pips (pipColour) {}
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;

private:
    juce::Colour pips;
};

class AboutOverlay : public juce::Component
{
public:
    AboutOverlay();

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { setVisible (false); }
};

// The whole 940x700 control surface at its fixed logical size. The editor
// hosts this behind an AffineTransform so one scale factor resizes the
// pixel-perfect layout instead of reflowing it.
class EditorContent : public juce::Component,
                      public juce::TooltipClient,
                      public juce::FileDragAndDropTarget,
                      private juce::Timer
{
public:
    static constexpr int baseWidth = 940, baseHeight = 700;

    explicit EditorContent (OpenGlitchAudioProcessor&);

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override; // drag-and-drop hint
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    juce::String getTooltip() override; // hints that the logo opens the About card

    // Loop-player drag-and-drop (standalone only)
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;
    void fileDragEnter (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;

private:
    void timerCallback() override;
    void refreshLoopStrip();
    void openLoopFileChooser();
    void loadLoopFileIntoPlayer (const juce::File& file);
    static juce::Rectangle<int> logoBounds() { return { 18, 8, 190, 36 }; }

    OpenGlitchAudioProcessor& processorRef;

    GlitchTimeline timelineView;
    SequencerBar sequencerBar;
    EffectPanel effectPanel;
    LfoPanel lfoPanel;
    MasterPanel masterPanel;
    juce::Label lcdLabel;
    juce::Label statusLabel; // transport/tick diagnostics
    juce::TextButton clearButton { "CLEAR" };
    DiceButton diceButton { "DICE", glitch::palette::text };
    DiceButton fillDiceButton { "FILL DICE", glitch::palette::lamp };
    juce::TextButton fxDiceButton { "FX" };
    juce::TextButton shiftLeftButton { "<" };
    juce::TextButton shiftRightButton { ">" };
    HistoryButton undoButton { false };
    HistoryButton redoButton { true };

    // Standalone loop player strip
    juce::TextButton loopOpenButton { "OPEN" };
    juce::TextButton loopPlayButton { "PLAY" };
    juce::Label loopNameLabel;
    std::unique_ptr<juce::FileChooser> loopChooser;
    bool fileDragActive = false;

    AboutOverlay about;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EditorContent)
};

class OpenGlitchAudioProcessorEditor : public juce::AudioProcessorEditor
{
public:
    explicit OpenGlitchAudioProcessorEditor (OpenGlitchAudioProcessor&);
    ~OpenGlitchAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    OpenGlitchAudioProcessor& processorRef;
    OpenGlitchLookAndFeel lookAndFeel;
    EditorContent content;
    juce::TooltipWindow tooltips { this, 600 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (OpenGlitchAudioProcessorEditor)
};
