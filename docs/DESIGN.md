# OpenGlitch — design notes

Working notes on how OpenGlitch is put together, moved out of the README.
The control-by-control comparison against the original Glitch 1.3 panel
lives in [PARITY.md](PARITY.md).

## Big picture

The nine effects are C++ (`src/Glitch2Engine.h`). Everything after them is a
Pure Data patch (`pd/main.pd` plus abstractions, editable in
plain Pd-vanilla) compiled to C by [hvcc](https://github.com/Wasted-Audio/hvcc)
at CMake configure time, built as a static library, and wrapped in JUCE 8
(processor + custom GUI). Editing any patch file re-runs hvcc automatically
on the next build.

- `pd/glitch_clock.pd` — the 16-step sequencer
- `pd/fx_dry.pd` — the input from the effects
- `pd/glitch_post.pd` — the step envelope
- `pd/glitch_master.pd` — master drive / filter / mix
- `src/` — JUCE processor and editor
- `tools/` — headless screenshot renderer and demo-audio renderer

## One clock

JUCE drives the sequencer everywhere. When a DAW timeline is present the Pd
metro is switched off and every 16th note is derived from `ppqPosition` and
scheduled sample-accurately into the Heavy context, so the grid locks to
the DAW bar and follows loops, relocates and tempo changes. Step 1 is always
the start of a bar; on transport stop the engine falls back to clean dry.

JUCE also decides *what* plays and when. The arrangement is a list of
regions (start, length, effect) in musical ticks, 240 per 16th, so 1/32
(120) and 1/16-triplet (160) edges are exact. On every 16th grid line, and
at each region edge that falls between grid lines, the engine sends the
value (effect, dry or Tie to keep the current effect going) on `host_fx`,
then `host_tick` with an index of 16 or more, each scheduled to the exact
sample. Indices from 16 up skip the patch's own 16-step table (which
`host_tick` 0–15 still uses, so the patch works standalone in Pd), and the
playhead output echoes the index back. The regions come from the active
loop pattern or, in Song mode, the song. When playback starts inside a
region (transport start, relocate, loop jump) the engine triggers it at
once instead of waiting for the next edge. The editor publishes region
lists to the audio thread through a wait-free triple buffer. Without a timeline a virtual transport free-runs, so swing, chaos
and spans behave identically in DAWs and standalone.

Swing (0–100%) is sample-accurately scheduled. Regions are stored straight
and played through a piecewise-linear warp within each 8th, so an off-beat
16th lands late and anything between grid lines moves in proportion. The
timeline draws the same warp: when swing changes, the off-beat lines and
the regions snapped to them move together.

OpenGlitch's Stretcher reads a 10 s capture buffer, which caps its regions at
D/(1 − speed), where D is 9.9 s; some C++ effects stop at 15 s (see below). The editor won't let a region be drawn or
resized past its effect's limit at the current tempo (the length readout
turns red at MAX); if the tempo drops later, playback cuts the region at
the limit.

## Sequencer and effects

Nine effects; only one sounds at a time, faded in with a
crossfade (SMOOTH, 1–30 ms). Effect indices:

| # | Effect | Character | Controls |
|---|--------|-----------|----------|
| 0 | Dry | untouched input | — |
| 1 | TapeStop | slows to a stop across the region (C++ only, see below) | `g2_tape_down`, `g2_tape_up`, `g2_tape_mode` |
| 2 | Modulator | ring mod, tremolo → metallic (C++ only) | `g2_mod_freq`, `g2_mod_depth`, `g2_mod_fm`, `fx_mod_sync`; behind MORE: `g2_mod_osc`, `_spread`, `_attack`, `_release` |
| 3 | Retrigger | repeats the start of the region (C++ only) | `g2_retrig_start`, `_end`, `_link`, `_glide`, `_decay`, `_pitch` |
| 4 | Shuffler | plays recent slices in random order (C++ only) | `g2_shuf_size`, `_range`, `_reverse` |
| 5 | Reverser | plays what came before the region backwards (C++ only) | `g2_rev_length`, `g2_rev_bounce` |
| 6 | Crusher | lower sample rate and bit depth (C++ only) | `g2_lofi_freq`, `_bits`, `_type`; behind MORE: `_fm`, `_attack`, `_release` |
| 7 | Gater | rhythmic chopper (C++ only) | `g2_gate_step`, `_smooth`, `_duty` |
| 8 | Delay | tempo-synced damped echo that rings once more, half as loud, after the region (C++ only) | `g2_delay_time`, `g2_delay_feedback` |
| 9 | Stretcher | slows time, in grains or like tape | `g2_str_speed`, `_grain`, `_smooth`, `_keep_pitch`; behind MORE: `_gm`, `_attack`, `_release` |

Step parameters carry an 11th choice ("Tie") for **spans**: tied steps don't
re-trigger — a tape stop winds down across the whole span, a retrigger keeps
looping its first slice, a reverser reverses the full length, and filter
sweep envelopes stretch across the span.

`seq_chaos` randomly overrides the programmed grid. DICE fills the active
pattern with a musically weighted random grid (occasionally tying spans);
the second die (amber pips) rolls the same way without rests, so effects
cover the whole pattern (in Song mode, the bars on screen) with no dry gaps;
the FX randomiser dices every effect knob and output strip, with a non-zero
Seed making rolls reproducible and advancing per press.

**Modes:** `seq_mode` (automatable) picks **Loop** or **Song**. Loop plays
the pattern on repeat. Song plays a song-long region list (16,384 16ths, about 34 minutes at
120 BPM: 1024 bars of 4/4) where each region sounds once, at its own song position;
gaps are dry and regions may cross bar lines. Song and pattern regions live
in the plugin state (`SONG` and `PATTERNS` children holding
`start:length:effect` strings), not in parameters, so individual steps are
not automatable. Hosts
don't report a project's length, so the song length in bars is a setting
that also grows when playback runs past it.

**Meter:** one time signature for the session, used by both modes. It is
the DAW's when the host reports one the timeline can show (denominators 2,
4, 8 or 16, bars up to 64 16ths); otherwise the manual meter from the
METER menu, which is saved with the session. Playback counts 16ths from
the song start in any meter, so the meter only groups them: the ruler's
bars and beats (compound meters such as 6/8 count dotted beats), Song
mode's zoom, scrolling, song length and bar-wide DICE/CLEAR, Loop mode's
zoom to whole bars, and the "bar" LFO and Mod Sync rates. Bars are counted
from the song start with the current meter; meter changes inside a DAW
project aren't followed bar by bar.

**Patterns (Loop mode):** 16 banks, per-pattern length (1–64 steps, so up
to 4 bars) for odd meters and polymeter, and MIDI notes 36–51 (C1–D#2)
switch banks live (ignored in Song mode). Edits always
record into the active slot; shift-click a slot copies the current pattern
there; `<` `>` rotate the grid within its length. Four factory templates
(stutter, buildup, halftime wreck, ambient smear) sit on T1–T4.

## The effects

Each effect takes the best of OpenGlitch's original version and Glitch 2's.
The Modulator is Glitch 2's plus OpenGlitch's tempo sync.
The Retrigger is Glitch 2's plus OpenGlitch's pitch: pitched up, a repeat
needs more audio than has gone by, so it starts before the region and ends
where an unpitched one would. Its two lengths start linked, which gives
OpenGlitch's steady repeats. The Shuffler is Glitch 2's slicing with one slice length, and
OpenGlitch's way of choosing: every slice in range is equally likely, the live
one included, and the range reaches back before the region (but not before
playback started). A slice picked to play backwards is always an earlier one.
The Reverser is OpenGlitch's: one pass backwards from the region's start, or a
new one every LENGTH. Anything from before playback started is silence. BOUNCE
is closer to Glitch 2's: back for half of LENGTH and forwards for the other
half, over and over the same audio, but from before the region, not inside it.
The Crusher is Glitch 2's, with bit depths up to 16.
The Gater has Glitch 2's soft edges and note lengths with OpenGlitch's duty, in
place of a drawn pattern of levels. A step is one chop, on and off.
The Delay has OpenGlitch's darkening repeats and Glitch 2's note lengths and
tape-like glide to a new time. FEEDBACK also sets the first echo's level. When
its region ends, the echoes stop repeating and what is in the line plays out
once at half level, over whatever comes next, so they are gone one TIME later.
The Stretcher is Glitch 2's grains without the jitter. With KEEP PITCH off it
plays the recording at SPEED instead, as OpenGlitch's did, so the pitch drops too.

They live in `src/Glitch2Engine.h`, free of JUCE and Pd. The engine sits in
front of the patch (inputs 3 and 4 of `main.pd`). It passes the input through
untouched until a region triggers an effect. It has the effects' output strips
(a four-pole filter with Glitch 2's default resonance) and the fades between
regions: SMOOTH sets them, up to the region's own length, with 1 ms as default
and minimum. The Delay fades what it takes in the same way.

Its other effects start clean at every trigger and know only the audio since
then. TapeStop, Reverser and Stretcher regions can be 15 s long; the others have no limit.

Defaults are mostly Glitch 2's. The exceptions: Retrigger's glide and decay go by the
region's length (0 to 200%) instead of a note length, TapeStop winds down across
the whole region (Glitch 2 itself: a 1/4 note), and the Crusher starts at 4 kHz
(Glitch 2 itself: 11025 Hz).

Chaos is rolled in the processor, not the patch, which only counts steps.

## Output stages

Every effect has its own output strip — filter (Off/LP/HP/BP/BS + freq), pan,
mix, gain — like the original's column strips, applied by the engine. Filter sweep envelopes (Down / Up /
Tri / Sine / Square) sweep the cutoff across each step in octaves, per
effect and on the master filter.

The master section adds a multimode filter (lowpass / highpass / bandpass —
the bandpass is a hip~/lop~ series pair) with Resonance (a bp~ peak layered
on the cutoff) and Filter Mix, Overdrive with a parallel Overdrive Mix, a
per-step decay envelope, and a ramped, click-free output volume. Mono
tracks are supported: mono in is duplicated, mono out averaged.

## LFOs

Two tempo-synced LFOs (sine / tri / saw / square / S&H random, 1/16 to
4 bars, ppq-locked to the DAW bar). Every knob with a range
on an effect is a target, as are the master section's and every
effect's output knobs; `lfoTargets()` lists them and the menu groups them by
effect. At full depth an LFO moves a knob by up to half its travel either way,
and a note length between half and double, without steps (a few frequency and
level targets have ranges of their own, in `LfoEngine.h`). LFO 2 can instead
drive LFO 1's rate or depth for cascaded, derivative modulation. The modulation scope draws
both LFOs over the bar from the real coupled math, so when LFO 2 warps
LFO 1's rate you watch the trace warp exactly as it sounds. The Modulator's
SYNC selector locks its ring-mod frequency to divisions from 1/16 to a bar.

## Parameters and state

Every parameter is exposed to the DAW through a JUCE
`AudioProcessorValueTreeState` (grouped Sequencer / Effects / Master, step
slots as named choices, proper units and log skews, `bypass` reported as
the host bypass parameter). Plugin state — including the editor scale —
saves and restores with the session. The sequencer emits a `playhead`
output parameter for the GUI.

Caveat for contributors: adding entries to an `AudioParameterChoice`
rescales saved normalized values in old sessions. That was accepted policy
before 1.0; from 1.0 on, changing a choice list needs a real migration
strategy.

## GUI

The pattern is edited on a timeline (`GlitchTimeline`): a palette of the nine
effects above one lane, under a ruler labelled with song positions
(bar.beat in the session meter) and, where there is room, the time in seconds. The SNAP menu
picks the grid edits snap to: 1/4, 1/8, 1/8 triplet, 1/16, 1/16 triplet or
1/32, counted from each bar line (so a 1/4 grid in 7/8 still starts on every
downbeat, and the bar's last cell is shorter), or Off, which
places starts and ends on any tick (a dropped chip or a click still makes
a 1/16, resizes stop at 1/64, and the arrow keys nudge by 1/64). Off also
frees the effects' note-length knobs (`NoteLengthParameter`): they take any
length between their notes and show it in ms at the current tempo. The value
is still a share of the beat, so it follows tempo changes; with Snap on, the
nearest note is what plays. While
drawing or resizing, a tag shows the region's length as a note value and
in ms (e.g. "3/32 · 94 ms"; lengths that aren't a note value show only the
time). In Loop mode the lane spans the pattern,
zoomed to fit its length (1–4 bars). In Song mode it is a window onto the
whole song: 1, 2 or 4 bars on screen, scrolled a bar at a time with the
arrow buttons (shift: a screen), the mouse wheel or the overview strip under
the lane, or paged along with the playhead by FOLLOW (scrolling by hand turns
it off). The Song-mode strip reads FOLLOW, the arrows, ZOOM, BARS.
Both dice and CLEAR act on the bars on screen in Song mode. Drag a palette chip onto the lane to drop that effect on a
snap line (or onto a region to recolour it), click-drag on empty lane to draw the
selected effect, drag a region to move it and its edges to resize it.
Double-click, Delete or the right-click menu removes a region; arrow keys
nudge the selected one. Edits overwrite: a region dropped inside another
trims it, and the remainder keeps playing after it.

The header's undo / redo arrows step through the processor's own history
of region edits: 50 steps, each the timeline it changed (the song or one
bank) and that list as it was before. A drag is one step (recorded on
mouse-up); DICE, CLEAR, a rotate, a template or a pattern copy is one each.
Undoing an edit to the other mode or another bank switches to it first.
Knobs, swing and lengths are parameters and stay with the DAW's undo, as do
Cmd/Ctrl+Z. Loading a state (a project, or the DAW's own undo) clears the
history. Every recorded edit and every undo/redo tells the host the session
changed (`updateHostDisplay` with `nonParameterStateChanged`): region edits
aren't parameters, so the DAW wouldn't otherwise know to ask to save.

The lane edits the processor's region lists through the pure functions in
the `timeline` namespace (`src/Regions.h` holds the shared region
helpers). A region at the loop start left by the rotate buttons is drawn as
a continuation of the region that wraps around from the loop end.

Behind the regions the processor's pattern-locked scope draws the peak
level into the engine (faint ghost) and out of it (coloured by the effect
playing at each bin), 16 bins per 16th, overwritten each pass; Song mode keeps
one trace per song 16th, so every bar shows what played there. Ahead of the
playhead is the previous pass, drawn dimmer. A NOW readout names the
sounding effect and song position, an LCD shows step and tempo, the bottom
panel swaps to the knobs of the last-picked effect, and the right-hand strip carries Chaos / Drive /
Filter / Mix plus Bypass. Everything binds through APVTS attachments. The
window is resizable (locked aspect ratio, scale persisted in plugin state),
every control has a tooltip, and clicking the logo opens the About overlay.

The standalone doubles as a loop player: drop a WAV/FLAC on the window and
it loops through the engine.

## Tests

A Catch2/CTest suite covers four layers: the Heavy DSP engine driven
directly (sequencer, effects, external clock, swing/length timing, filter
modes), the pure LFO/modulation math, full host simulation (a fake
`AudioPlayHead` feeding transport/tempo/ppq to the real processor — the
layer neither pluginval nor DSP tests can see), and wrapper tests that load
the actual built `.vst3` like a DAW. Each test case runs as an isolated
process with a timeout, so hangs fail instead of blocking. CI additionally
runs [pluginval](https://github.com/Tracktion/pluginval) at strictness 5 on
every platform.

## Tools

`-DOPENGLITCH_BUILD_TOOLS=ON` builds two console apps:

- `OpenGlitchScreenshot` renders the editor to PNG without a display
  (after running real audio through the engine); `--about` renders the
  About overlay, `--scale` a resized editor.
- `OpenGlitchRender` renders the demo pattern and each effect solo to WAVs
  in `build/renders/` for manual A/B against the original Glitch 1.3.

## CI and releases

`build.yaml` builds Linux (VST3, LV2, Standalone), macOS (VST3, AU,
Standalone, arm64+x86_64 universal) and Windows (VST3, Standalone), runs
ctest and pluginval, and packages each platform with the
`openglitch_package` CMake target. Feature branches and pull requests don't
build on their own: start one from Actions → Build → Run workflow, for all
platforms or just one, or with `gh workflow run build.yaml --ref <branch>`.

`release.yaml` runs that build on every merge to main. It also runs
[release-please](https://github.com/googleapis/release-please), which keeps
a release pull request open with the next version and the changelog, worked
out from commit messages: `fix:` is a patch, `feat:` a minor version, and
`feat!:` a major one. Merging that pull request tags the version, creates the
GitHub release and attaches the zips. Squash-merge pull requests, so that
their titles become those messages. release-please also updates
`project(VERSION)` in CMakeLists.txt, so don't change it by hand.
