# dBlue Glitch 1.3 → OpenGlitch parity map

Control-by-control comparison against the original Glitch 1.3.05 panel
(`docs/original-dblue-glitch-1.3.png`). **Implemented** = same capability,
**Adapted** = same musical intent, different control shape, **Deferred** =
not in 1.0.

## Top strip

| Original | OpenGlitch | Status |
|---|---|---|
| Amount | `master_mix` (MIX fader) | Adapted — one wet/dry blend instead of Amount + Output Mix |
| Seed | `seq_seed` (SEED box) | Implemented — also seeds chaos and the shuffler; 0 = fresh seed each session |
| De-Click | `seq_declick` (CLICK fader, 1–30 ms) | Implemented — drives every effect gate's equal-power crossfade |
| Step Envelope (steps + mode) | `seq_stepenv` (ENV fader) | Adapted — single per-step volume decay over the step/span |
| Overdrive Mix / Gain | `master_drive_mix` / `master_drive` | Implemented |
| Master Filter shape row | `master_sweep_shape` + `master_sweep_amt` | Implemented — sweep envelopes per step |
| Master Filter Mode / Mix / Freq / Q | `master_filter_type` / `master_filter_mix` / `master_lowpass` / `master_reso` | Implemented |
| Master Output Mix / Volume | `master_mix` / `master_volume` | Implemented |
| Disable MIDI / Disable Transport | — | Deferred — hosted transport is auto-detected; standalone free-runs |

## Sequencer row

| Original | OpenGlitch | Status |
|---|---|---|
| Chosen Effect (R, 1–9) + block timeline | Timeline lane snapped to 1/4 – 1/32 (incl. 1/8T and 1/16T) or free (drag in, move, resize, live waveform) | Adapted — deliberate redesign |
| Randomise Steps / FX / Both | Dice (steps; a second die rolls without rests) + FX (effect params) | Implemented — "Both" = press both |
| Templates 1–4 | T1–T4 buttons | Implemented |
| Pattern Bank 1–16 | PTN 1–16 + `pattern_select` + MIDI notes 36–51 | Implemented |
| Right-click MIDI learn | — | Deferred |
| Length arrows | `seq_length` slider (1–16) | Implemented |
| Shift arrows | `<` `>` header buttons | Implemented |
| — | `seq_swing`, `seq_chaos`, two LFOs (LFO2 can drive LFO1) | OpenGlitch additions |

## Effects

| # | Original controls | OpenGlitch | Status |
|---|---|---|---|
| 1 TapeStop | SlowDown / Delay / SpeedUp | `g2_tape_down`, `g2_tape_up`, `g2_tape_mode` | Adapted — follows Glitch 2: slow-down and speed-up times plus a play mode |
| 2 Modulator | Frequency | `g2_mod_freq`, `g2_mod_depth` and more + `fx_mod_sync` tempo-sync | Implemented (sync is an addition; phase resets per region) |
| 2 Modulator | Spread / FM Amt / FM Speed / Sine Mix | — | Deferred |
| 3 Retrigger | Speed | `g2_retrig_start`, `g2_retrig_end`, `g2_retrig_link` | Adapted — note lengths |
| 3 Retrigger | Pitch | `g2_retrig_pitch` (works across the full range, incl. pitch-up) | Implemented |
| 3 Retrigger | Length / S.Change | — | Deferred |
| 4 Shuffler | Minimum / Maximum | `g2_shuf_size`, `g2_shuf_range`, `g2_shuf_reverse` | Adapted — one slice length, range in beats |
| 5 Reverser | Left / Right | `g2_rev_length`, `g2_rev_bounce` | Adapted — no per-channel amounts; bounce is an addition |
| 5 Reverser | Ping Pong mode | — | Deferred |
| 6 Crusher | Amount (bits) | `g2_lofi_bits` (1–16, LFO-modulatable) | Implemented |
| 6 Crusher | Quantise | `g2_lofi_freq` (sample-rate decimation), with `g2_lofi_fm` | Adapted |
| 6 Crusher | Smooth | — | Deferred |
| 7 Gater | Speed / Length | `g2_gate_step` / `g2_gate_duty`, `g2_gate_smooth` | Implemented |
| 7 Gater | Volume | `fx7_gain` (per-effect output gain) | Adapted |
| 8 Delay | Size | `g2_delay_time` (note lengths) | Adapted |
| 8 Delay | Feedback | `g2_delay_feedback`; one more echo rings past the region | Adapted |
| 8 Delay | Dry Vol / Wet Vol | `fx8_mix` / `fx8_gain` | Adapted |
| 8 Delay | Separation | — | Deferred |
| 9 Stretcher | Divisor / Amount / X-Fade | `g2_str_grain` / `g2_str_speed` / `g2_str_smooth` | Adapted — KEEP PITCH picks grains or tape |

## Per-effect column footer (all 9 effects)

| Original | OpenGlitch | Status |
|---|---|---|
| Init / Rand per effect | global FX dice (seeded) | Adapted |
| Probability ("50") / S / G toggles | — | Deferred |
| Sweep shape row | `fxN_sweep_shape` / `fxN_sweep_amt` | Implemented |
| Filter Mode / Freq | `fxN_post_mode` / `fxN_post_freq` (smoothed) | Implemented — shared post stage snapped per trigger |
| Filter Q | — (resonance lives on the master filter) | Deferred |
| Pan / Mix / Gain | `fxN_pan` / `fxN_mix` / `fxN_gain` | Implemented |

## Not in the original

Tie spans drawn on the timeline, per-step chaos amount, two tempo-synced LFOs
with cascaded modulation (LFO2 → LFO1 rate/depth), crush-bit LFO target,
per-effect filter sweep envelopes, seeded reproducible randomness, standalone
drop-in loop player, resizable UI.
