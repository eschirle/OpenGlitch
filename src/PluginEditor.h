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

// The timeline's editing model. Cells are 16ths holding step values (0 =
// dry, 1..9 = effect trigger, 10 = Tie); a region is a trigger followed by
// its Ties. The processor stores the arrangement as regions in ticks (see
// Regions.h) and hands the timeline the same thing as cells: the active
// pattern's in Loop mode, the song's in Song mode. These pure functions
// convert between cells and regions and implement the edits, so gestures are
// testable without a mouse.
namespace timeline
{
    using Cells = std::vector<int>;
    constexpr int tie = 10;

    struct Region
    {
        int start = 0, length = 1, effect = 1;
        // Leading Ties at the loop start that carry the region wrapping around
        // from the end of the loop (left there by the rotate buttons). Drawn
        // in the wrapped effect's colour; written back as Ties, not a trigger.
        bool continuation = false;
        int end() const noexcept { return start + length; } // exclusive
        bool contains (int cell) const noexcept { return cell >= start && cell < end(); }
    };

    // wrapLength is the loop length (leading Ties continue the region that
    // reaches the loop end); 0 for the song grid, which doesn't wrap.
    std::vector<Region> regionsFrom (const Cells& cells, int wrapLength);
    Cells cellsFrom (const std::vector<Region>& regions, size_t size);

    // Index of the region covering a cell, or -1.
    int regionAt (const std::vector<Region>& regions, int cell);

    // Every edit returns new cell values. Inserting overwrites whatever it
    // lands on: overlapped regions are trimmed, and the part past the
    // inserted one survives as its own region.
    Cells inserted (const Cells& cells, int wrapLength, Region region);
    Cells drawn (const Cells& cells, int wrapLength, int effect, int fromCell, int toCell);
    Cells dropped (const Cells& cells, int wrapLength, int effect, int cell); // recolours a hit region
    Cells moved (const Cells& cells, int wrapLength, int regionCell, int newStart);
    Cells resized (const Cells& cells, int wrapLength, int regionCell, int newStart, int newEnd);
    Cells removed (const Cells& cells, int wrapLength, int regionCell);
    Cells recoloured (const Cells& cells, int wrapLength, int regionCell, int effect);
} // namespace timeline

// The glitch timeline. A palette of the nine effects sits above one lane
// snapped to the 16th-note grid, under a bar.beat ruler, with the live
// waveform passing through the engine behind coloured effect regions.
//   Loop mode: the lane is the repeating pattern (1-4 bars, zoomed to fit).
//   Song mode: the lane is a window onto the whole song (1, 2 or 4 bars on
//   screen, scrolled with the wheel or the overview strip, or following the
//   playhead); every effect sounds once, where it was placed.
// Gestures:
//   drag a palette chip onto the lane   drop that effect on a 16th
//   click-drag on empty lane            draw the selected effect
//   drag a region / its edges           move / resize it
//   double-click, right-click, Delete   remove (right-click also recolours)
class GlitchTimeline : public juce::Component,
                       public juce::TooltipClient
{
public:
    explicit GlitchTimeline (OpenGlitchAudioProcessor& proc);

    juce::String getTooltip() override;

    // Called whenever an effect is picked (palette chip or region), so the
    // knob panel can follow.
    std::function<void (int effectIndex)> onEffectTouched;

    void refresh();     // editor timer: playhead, follow, waveform, song sync
    void clearAll();    // Loop: the whole pattern. Song: the bars on screen.
    void diceVisible(); // Song: roll the bars on screen.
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

    // Edits (public for tests). Cells are pattern steps in Loop mode and
    // absolute song 16ths in Song mode.
    void dropEffect (int effect, int cell);
    void drawRegion (int effect, int fromCell, int toCell);
    void moveRegion (int regionCell, int newStart);
    void resizeRegion (int regionCell, int newStart, int newEnd);
    void removeRegion (int regionCell);
    void recolourRegion (int regionCell, int effect);

    int getSelectedEffect() const noexcept { return brush; }
    void selectEffect (int effect);

    // The window on screen, in cells.
    int viewStart() const noexcept;
    int viewCells() const noexcept;
    void scrollToBar (int bar); // Song mode; a user scroll also turns Follow off
    void scrollBy (int bars);   // Song mode, by hand (the sequencer bar's arrows): Follow off

    // Layout, in local coordinates.
    juce::Rectangle<float> paletteBounds() const;
    juce::Rectangle<float> chipBounds (int effect) const;
    juce::Rectangle<float> rulerBounds() const;
    juce::Rectangle<float> laneBounds() const;
    juce::Rectangle<float> overviewBounds() const; // Song mode only
    float cellX (double cell) const;

private:
    enum class Drag { none, draw, move, resizeStart, resizeEnd, chip, overview };
    enum class Edge { none, start, end };

    const timeline::Cells& cells() const noexcept { return songMode ? songCells : loopCells; }
    int wrapLength() const noexcept { return songMode ? 0 : patternLength; }
    int contentEnd() const noexcept; // cells past this never play (loop length / song end)
    bool isPastSongLimit() const noexcept // playhead beyond the last bar Song mode can hold
    {
        return songMode && songPos >= (double) OpenGlitchAudioProcessor::songCells;
    }
    long long songIndexOf (int cell) const noexcept; // song 16th shown at a cell (ruler, grid)
    void rebuildRegions();
    void syncFromProcessor(); // re-read both arrangements if the processor's changed
    void userScroll (int bar);

    int moveLimit (int length) const noexcept; // last start a moved region may take
    int cellAt (float x) const;      // cell under x, clamped to the window
    int boundaryAt (float x) const;  // nearest grid line under x, in the window
    int effectChipAt (juce::Point<float>) const;
    int regionIndexAt (juce::Point<float>, Edge& edge) const;
    void commit (const timeline::Cells& next);
    void showRegionMenu (int regionCell);
    void paintPalette (juce::Graphics&);
    void paintRuler (juce::Graphics&, double playCell);
    void paintLane (juce::Graphics&, double playCell);
    void paintOverview (juce::Graphics&);
    juce::String positionLabel (long long sixteenth, bool withSixteenth) const;

    OpenGlitchAudioProcessor& processor;
    timeline::Cells loopCells = timeline::Cells ((size_t) OpenGlitchAudioProcessor::maxLoopSteps, 0);
    timeline::Cells songCells = timeline::Cells ((size_t) OpenGlitchAudioProcessor::songCells, 0);
    int syncedVersion = -1;
    std::vector<timeline::Region> regions; // of the current mode's cells
    std::unique_ptr<juce::ParameterAttachment> lengthAttachment, modeAttachment;
    bool songMode = false;
    int patternLength = 16;

    // Song view (mirrors the processor's saved view settings).
    int zoomBars = 1, scrollBar = 0, songBars = 32;
    bool follow = true;
    float wheelAccum = 0.0f;

    int brush = 3;           // selected effect: chip highlight, draw colour, knob panel
    int selectedStart = -1;  // start cell of the selected region, -1 = none
    int playStep = -1;       // engine's sounding cell (honours swing and chaos)
    double songPos = -1.0;   // continuous song 16th, -1 = stopped
    long long cycleStart = 0;  // song 16th where the current loop pass began
    int flashCell = -1;      // most recent trigger, flared briefly
    float flashAmount = 0.0f;

    Drag drag = Drag::none;
    timeline::Cells dragOrigin;
    int dragRegionStart = -1, dragRegionEnd = -1, dragAnchor = 0, dragGrabOffset = 0;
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
    int zoom = 1, scroll = 0, bars = 32;
    juce::Slider lengthSlider, swingSlider, barsSlider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> lengthAttachment,
        swingAttachment;
};

// Bottom panel: swaps to show the knobs of whichever effect was last touched.
class EffectPanel : public juce::Component
{
public:
    explicit EffectPanel (juce::AudioProcessorValueTreeState& state);

    void setEffect (int effectIndex);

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
    juce::Label title, blurb;
    juce::ComboBox modSyncBox;
    juce::Label modSyncLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> modSyncAttachment;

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
    OutKnob outKnobs[5]; // freq, pan, mix, gain, sweep amount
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
    juce::TextButton diceButton { "DICE" };
    juce::TextButton fxDiceButton { "FX" };
    juce::TextButton shiftLeftButton { "<" };
    juce::TextButton shiftRightButton { ">" };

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
