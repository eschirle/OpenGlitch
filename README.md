# GlitchGye

[![CI](https://github.com/eschirle/OpenGlitch/actions/workflows/ci.yml/badge.svg)](https://github.com/eschirle/OpenGlitch/actions/workflows/ci.yml)

![GlitchGye UI](docs/screenshot.png)

GlitchGye is a glitch effect plugin that lets you decide exactly when each
glitch happens in your song. It slices incoming audio and fires tape stops,
ring mod, retriggers, shuffles, reverses, bit crushes, gating, delay and
tape-drag stretches, and you place them on a timeline:

- **A more flexible Loop mode.** Effects are regions you drag in, move and
  stretch, snapped to note values from 1/4 down to 1/32 (with 1/8 and
  1/16 triplets), or placed freely.
- **Song mode.** Put a glitch at any point in the track and it plays there
  once, instead of repeating with a loop.
- **A live waveform behind the regions**, so you can see the audio and put
  the glitch exactly where you want it.

GlitchGye is built on [OpenGlitch](https://github.com/MiWCryptAnalytics/OpenGlitch)
by MiWCryptAnalytics, a free recreation of **dblue Glitch 1.3**, the
discontinued freeware glitch effect originally created by Kieran Foster.
This repository is a modified fork of OpenGlitch (changes from December
2026 on); see [What GlitchGye adds](#what-glitchgye-adds-to-openglitch).

It's an independent GPL project, not affiliated with or endorsed by
illformed or by the OpenGlitch authors. Under the hood the DSP is a Pure
Data patch compiled to C++ with [hvcc](https://github.com/Wasted-Audio/hvcc)
and wrapped in [JUCE 8](https://github.com/juce-framework/JUCE).

## What GlitchGye adds to OpenGlitch

- A timeline editor in place of the 16-step grid: effects are regions with
  a start and a length, drawn, dragged and resized on a lane under a
  bar.beat ruler with the time in seconds
- **Song mode**, a song-long timeline (about 34 minutes at 120 BPM) where
  every placed effect sounds once, at its own position; it scrolls, zooms
  (1, 2 or 4 bars) and can follow the playhead
- Loop patterns up to 64 16ths, with regions that can cross bar lines and
  wrap around the loop end
- Two versions of the Stretcher, switchable for A/B comparison: OpenGlitch's
  own, and one that follows how Glitch 2 does it, with its own controls. The
  other eight effects have settled on one version each
- Snap to 1/4, 1/8, 1/8 triplets, 1/16, 1/16 triplets or 1/32 (counted from
  each bar line), or off for free placement; regions
  move with swing, and a length readout shows notes and milliseconds while
  you drag
- A live waveform behind the regions, coloured by the effect that played
- UNDO / REDO buttons for timeline edits (50 steps); region edits also mark
  the DAW project as changed, so it asks to save
- Effects that replay recent audio stop at their longest usable length
  (a 10 s capture buffer, up from 4 s)
- The DAW's time signature (or one you pick) sets bars, beats and the
  bar-synced LFO rates
- Larger UI text and the GlitchGye name and logo

## Highlights

- Nine effects on a timeline lane: drag an effect onto the bar, drag its
  edges to make it longer (a tape stop that winds down over four steps, a
  reverser that flips a whole bar), drag it to move it. Regions snap to
  1/4 to 1/32 lines, including triplets (or go anywhere with snap off), follow swing, and show their length in
  notes and milliseconds while you drag
- Bars and beats follow the DAW's time signature (or a meter you pick when
  the DAW doesn't report one), including the bar-synced LFO rates
- Two modes: **Loop** repeats a pattern of up to 64 16ths; **Song** gives every
  bar of the track its own glitches, so an effect you place on beat 3 of
  bar 1 plays there once and never repeats. Song mode scrolls (1, 2 or 4
  bars on screen) and can follow the playhead; the mode is automatable
- A live waveform behind the regions shows what goes into the engine and
  what comes out, coloured by the effect playing at each moment
- 16 pattern banks, switchable live over MIDI (notes 36–51, Loop mode), with
  per-pattern length and swing for odd meters and polymeter loops
- Chaos, two one-click dice (one leaves dry gaps, one covers every step),
  and an FX randomiser with a reproducible seed
- Two tempo-synced LFOs that can move nearly every effect and master knob,
  with a live scope — LFO 2 can modulate LFO 1's rate
  or depth for cascaded movement
- Per-effect output strips (filter, pan, mix, gain) plus a master multimode
  filter with resonance, overdrive, and filter sweep envelopes
- Locks sample-accurately to the host transport; the standalone free-runs
  with identical timing, and you can drop a WAV/FLAC on it to loop through
  the engine

## Download

Grab the zip for your platform from the
[releases page](https://github.com/eschirle/OpenGlitch/releases).
Each one contains the standalone app and:

- **Windows** — VST3
- **macOS** — VST3 and AU (universal: Apple Silicon + Intel)
- **Linux** — VST3 and LV2

Copy the plugin into your usual folder (`~/.vst3` and `~/.lv2` on Linux,
`~/Library/Audio/Plug-Ins` on macOS, `C:\Program Files\Common Files\VST3`
on Windows).

The macOS builds are not code-signed, so Gatekeeper will quarantine them.
After unzipping, clear the flag with:

```sh
xattr -cr GlitchGye.vst3 GlitchGye.component GlitchGye.app
```

## Building

Requirements: CMake ≥ 3.22, a C++17 compiler, Python ≥ 3.9, and on Linux
the usual JUCE dev packages (ALSA, X11, freetype, fontconfig — the exact
apt list is in [.github/workflows/ci.yml](.github/workflows/ci.yml)).

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

The first configure fetches JUCE and hvcc and installs hvcc into a
virtualenv inside `build/`. The Pd patch is recompiled automatically
whenever it changes, and built plugins are copied into your user plugin
folders (pass `-DOPENGLITCH_INSTALL_PLUGIN=OFF` to skip that).

To run the tests:

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release -DOPENGLITCH_BUILD_TESTS=ON
cmake --build build -j
ctest --test-dir build -j$(nproc)
```

## Documentation

- [docs/DESIGN.md](docs/DESIGN.md) — how it works: the Pd → hvcc → JUCE
  pipeline, the clock, effects and parameters, tests
- [docs/PARITY.md](docs/PARITY.md) — control-by-control comparison with the
  original Glitch 1.3

## License

GPLv3 — see [LICENSE](LICENSE). GlitchGye is a modified version of
[OpenGlitch](https://github.com/MiWCryptAnalytics/OpenGlitch), also GPLv3.
Original concept by Kieran Foster; this project is not affiliated with
illformed. The plugin is built with JUCE 8, whose open-source license is
the AGPLv3, so the built binaries include AGPLv3 code. Bundled fonts
(Rubik Glitch, Space Mono) are under the SIL Open Font License.
