# RAGANA

RAGANA is a firmware for the M-VAVE FM-1 that turns it into a four-timbre mono synth with a step sequencer. Each
timbre (A to D) is one voice with its own engine, delay, resonator, filter, low-pass gate and modulation. The four
play together through a shared reverb and bus. The sequencer has 64 steps per timbre, parameter locks and live
recording.

**Status:** beta (0.9.x). It has been tested on one FM-1. Back up your unit before you install (see
[Install](#install)).

## How it's laid out

Each section button opens one area. **Press a button again to go to its next page**; when you come back,
it opens the page you were on last. The four knobs always work on what the screen shows, for the timbre you picked
with SELECT.

- **HOME**: the pattern at a glance: the four lanes, the mixer (each timbre's volume) and XMOD.
- **EDIT**: the timbre's engine and its knobs; ALGO changes the engine.
- **ENV**: the timbre's envelope, filter and sends (reverb, TIME, RES, the low-pass gate).
- **SEL**: the timbre's own effects: the TIME delay and the RES resonator.
- **LFO**: the modulators: LFO, sample and hold, AGIT.
- **ARP**: the arpeggiator.
- **FX**: the global effects, set once for all four timbres: reverb, GLUE, VELNS.
- **GLO**: tempo and sync, settings, MIDI.
- **SEQ**: GRID, the step sequencer on the keys.

The full list of pages is under [Where things are](#where-things-are).

![RAGANA audio path](images/audio-path.svg)

## Engines

Each timbre plays one of four engines. EDIT shows the engine's knobs on two pages (TONE 1 and TONE 2); ALGO changes
the engine.

**SPIGA**: a triangle core and its subharmonics, played against the timbre's own echoes.

| Knob | What it does |
| --- | --- |
| TUNE | the pitch, ±24 semitones |
| TONS (tones) | brings in the subharmonics one after another: 1/2, 1/3, 1/4 |
| TINT (tonic interference) | the echoes from TIME move the core's pitch (FM) |
| ACTV (activation) | drives the tone into a fold: brighter, and hotter into TIME |
| AINT (activation interference) | the echoes from TIME move the loudness (AM) |
| SUB (subharmonics) | how loud the subharmonics are against the core |
| TMOD (subs > TIME) | the octave-down subharmonic moves TIME's delay time (even with SUB at 0) |

**MODAL**: twelve resonators, struck by a burst of noise.

| Knob | What it does |
| --- | --- |
| TYPE | STR: harmonic partials, a string · MOD: a free bar's partials |
| MATR (material) | STR: stretches the partials like a stiff string · MOD: from a harmonic series to the bar's and past it |
| BRIT (brightness) | the strike's brightness, and how much shorter the high partials ring |
| DCAY (decay) | how long it rings, 0.05 to 10 s |
| EXCT (exciter) | NOTE: a strike with each note · DUST: random strikes as well |
| TUNE | the pitch, ±24 semitones |
| WET | the resonators against the bare strike |

**SWARM**: eight saws in short grains, spread around the note like a supersaw.

| Knob | What it does |
| --- | --- |
| SPRD (spread) | how far the eight voices are detuned: from a fine chorus to ±7 semitones |
| DENS (density) | how often new grains start |
| GRAN (grain) | how long a grain is, 6 to 190 ms |
| TUNE | the pitch, ±24 semitones |
| AUX | from saws to sines |

**WSHP**: a triangle through a waveshaper and a wavefolder.

| Knob | What it does |
| --- | --- |
| SHAP (shape) | from the triangle toward a square |
| FOLD | how much the wave folds over |
| ASYM (asymmetry) | lifts the wave off its middle before the fold |
| TUNE | the pitch, ±24 semitones |
| AUX | toward a rectified fold an octave up |

## The timbre's chain

The chain runs in the order of the picture above. The sends (TIME, RES, VERB) leave the dry sound whole.

**AMP** (ENV, page 1)
- ATK, HOLD, DEC: the AHD envelope. HOLD can follow the key (NOTE). DEC at its maximum holds the note.
- VOL: the timbre's volume. It is the same value as the timbre's knob on HOME > MIX.

**FILTER** (ENV, pages 2 and 3)
- CUT, RES, DRIV: a two-pole low-pass, its resonance, and a soft-clip drive into it.
- ENV: how far the filter's own AD envelope moves the cutoff, up or down.
- KTRK: key tracking.
- ATK, DEC: the filter's AD envelope.

**SEND** (ENV, page 4)
- VERB: the send to the reverb.
- TIME: the send to the timbre's delay.
- RES: the send to the timbre's resonator.
- LPG (LPG FOLLOW): a low-pass gate after the filter. It opens with the AHD and closes after it, at its own pace:
  127 follows the envelope closely, 1 lags about 60 s behind, 0 turns it off. It closes the echoes, the resonator
  and the reverb send as well.

**TIME**: the timbre's delay (SEL, pages 1 and 2)
- TIME: the delay time. FINE: ±23 ms around it.
- DCAY: the feedback. Past the middle the loop goes past unity and saturates, so it can ring on for ever.
- FILT, BASE: the low-pass and the high-pass inside the loop.
- ABSB (absorb): squashes the loop's loud passes.
- SELF: the echoes move their own delay time.
- SQZ (squeeze): a compressor inside the loop, with up to ×4 feedback under it.

**RES**: a short modulated resonator after TIME (SEL, page 3)
- DEP, SPD: how far and how fast its delay swings.
- FB: its feedback, positive or negative.
- LP: its tone.

## Modulation

**LFO** and **S+H** (LFO, pages 1 and 2). One of each per timbre.
- SPD / RATE: from 8 bars to 1/32, with triplets.
- WAVE (LFO): SIN, TRI, SQR, SAW, RMP, S+H. SLEW (S+H): smooths the steps.
- DEST: any engine knob, the AHD, VOL, the TIME knobs, the level, the pitch, the cutoff or the resonance.
- DPTH: the depth, either way.

**AGIT** (LFO, pages 3 and 4): a function generator, one per timbre.
- SPD: its speed.
- ANGL: its shape, from a falling ramp through a triangle to a rising ramp.
- MODE: FREE (free running), RTG.N / RTG.S (a loop restarted by each note / each step), ENV.N / ENV.S (one rise
  and fall per note / per step).
- AUD: AGIT heard as a sound, mixed into the voice.
- FLT, TIM, OSC, PIT: how much it moves the filter, the delay time, one knob of the engine (ACTV, MATR, SPRD or
  FOLD) and the pitch, either way.

**XMOD** (HOME, page 3): the timbres modulate each other's pitch. A timbre's knob sets how much it modulates the
others and how much they modulate it. All at 0: no XMOD.

**ARP** (ARP): an arpeggiator per timbre.
- MODE: OFF, UP, DOWN, U/D, RND, ORDR (as played).
- SPD: 1/32 to 1/4. RNG: 1 to 4 octaves. GATE: the note's share of the arp's step.
- Press ARP twice for HOLD.

## The bus

**Reverb** (FX, pages 1 and 4)
- DCAY (shown as a time), DAMP, SIZE, PRE (pre-delay up to 250 ms).
- DIFF (diffusion), MOD (modulation).
- ADPC: a 4-bit ADPCM crunch on the whole mix. DRIV: the bus drive.

**GLUE** (FX, page 2): a gritty compressor.
- GLUE: on or off; off keeps its amount.
- AMT: from light to slammed. MIX: dry against squashed.
- POS: BEFORE works inside each timbre, before its filter; AFTER works on the bus, after the reverb.

**VELNS** (FX, page 3): a noisy audio modulator inside each timbre, before its filter.
- SRC: what modulates: A, B, C, D, A+B or all.
- TONE: the modulator's tone. DPTH: how deep, per timbre. SAT: a saturation that comes in with DPTH.

After them: a soft limiter, then the FM-1's MASTER knob.

## The sequencer

- 64 steps per timbre, four pages of 16. On HOME each timbre has its LEN (length), SPD (speed from 1/8X to 2X), PROB
  (chance) and GLID (glide).
- GRID (SEQ): the steps on the keys. Hold a step for NOTE, LEN (note length, up to 8 steps), PROB and COND
  (condition); ratchets and slides on the held step too.
- Parameter locks on any knob: hold a step and turn, or record them live with REC, also on steps without a note.
- Control All: in GRID, hold OCT+ and turn a knob to move it on all four timbres.
- Undo, a fill, mutes, a two-stage panic. In GRID the empty steps 1, 5, 9 and 13 can glow faintly so you can find
  your place: GLO > SET LEDS turns it on or off (off by default), for every pattern.
- Patterns hold their sounds. 96 sound preset slots, with names.

## Where things are

Each section button opens the page you last used in that section. Press the button again for the next page.

| Button | Pages |
| --- | --- |
| HOME | the four lanes at a glance · MIX (each timbre's VOL) · XMOD |
| EDIT | TONE 1-2 (the engine's knobs; ALGO changes the engine) · SAVE (name and store a preset) |
| ENV | AMP · FILT 1-2 · SEND |
| SEL | TIME 1-2 · RES |
| LFO | LFO · S+H · AGIT 1-2 |
| ARP | ARP |
| FX | VERB · GLUE · VELNS · VERB 2 |
| GLO | TIME (tempo, swing, sync, clock out) · SET · MIDI |
| SEQ | GRID |

**MIDI** over USB and the TRS jack: one channel per timbre (A to D), clock in and out, and TRS thru. The USB device
is named `RAGANA FM-1`.

## Install

**The recommended way to install RAGANA is [M-Flasher](https://github.com/jvitkauskas/m-flasher)** (free, for
Windows, macOS and Linux). M-Flasher backs up the whole flash before it writes anything, checks every write, and can
restore the backup or put any other firmware back later.

1. Download `ragana-X.Y.Z.fwsc` from this repository's [Releases](../../releases).
2. Get M-Flasher from its [download page](https://jvitkauskas.github.io/m-apps/flasher/), or read its
   [step-by-step guide](https://jvitkauskas.github.io/m-apps/flasher/guide/) first.
3. Put the FM-1 in download mode and connect it with a USB **data** cable, directly (no hub):
   - with [m-bootloader](https://github.com/jvitkauskas/m-bootloader) on the unit: hold **REC** while switching it on;
   - with M-VAVE's firmware or Felucca running: connect it and press **DOWNLOAD MODE** in M-Flasher;
   - with RAGANA already running (updating it): in M-Flasher, under HOW TO CONNECT, use **CHOOSE ITS MIDI PORT** and
     pick `RAGANA FM-1`. RAGANA answers M-Flasher's download-mode message.
4. **Make a backup first.** Then install the `.fwsc` file.
5. Unplug the unit and switch it off and on again.

**Your saves.**
- RAGANA keeps its patterns and sound presets in the FM-1's data area. **Updating RAGANA keeps them.** Patterns saved
  by RAGANA 0.9.2 or later are read by newer versions.
- RAGANA does not read other firmwares' saves, and its own store takes their place. If you come from another
  firmware, the M-Flasher backup is your copy of your old saves.

**Going back** to another firmware: install it with M-Flasher, or restore your backup.

## Build from source

```sh
python3 tools/fm1/build.py --release X.Y.Z       # the FM-1 package: build/fm1/ragana-X.Y.Z.fwsc
```

`build.py` needs JieLi's toolchain and SDK, as described in [`firmware/fm1/README.md`](firmware/fm1/README.md). The
`tools/gen_*.py` scripts regenerate the tables, fonts, icons and splash in `firmware/gen/`.

## Credits and licence

GPL-3.0-only ([LICENSE](LICENSE)).

- **Roots.** RAGANA began as a fork of [MONO2K](https://github.com/InigoHernandez/mono2k) by Inigo Hernandez and has
  since been reworked into its own instrument. Its core structure, parts of the sequencer, the FM-1 port and the
  delay and chorus code that TIME and RES grew from come from MONO2K.
- **Inspirations.** The SPIGA engine, AGIT, the VELNS audio modulator and the TIME delay are inspired by Make Noise
  instruments. MODAL, SWARM and WSHP are inspired by Mutable Instruments' Plaits engines. All of them are written anew
  for the FM-1; no code from those instruments is used. RAGANA is not affiliated with or endorsed by Make Noise or
  Mutable Instruments.
- **The FM-1 platform** (`firmware/fm1/`) is the open FM-1 work: Felucca by Leo Kuroshita (Hügelton Instruments), with
  SLOOP, Dinghy, FM-106 and Velo. Who made what is in
  [`firmware/fm1/LICENSES/CS-1-LICENSING.md`](firmware/fm1/LICENSES/CS-1-LICENSING.md).
- **Type**:
  - Elektron Pixel Font by savingaurora (FontStruct), CC BY-SA 3.0, adapted for MONO2K by Inigo Hernandez. The
    firmware's 1-bit renderings are licensed CC BY-SA 4.0. See
    [`assets/fonts/mono2k-pixel/ADAPTATION.md`](assets/fonts/mono2k-pixel/ADAPTATION.md).
  - Orbitron and Inter Tight, SIL OFL 1.1 (`assets/fonts/`).

Make Noise, Mutable Instruments, M-VAVE and FM-1 are trademarks of their owners.
