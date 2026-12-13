# RAGANA on the M-VAVE FM-1

The FM-1 build: RAGANA's core (`firmware/src`) on the open FM-1 platform. `m2k_fm1.c` is the glue between them: it
paces the sound and the screen and runs the CPU guard's side (`m2k_pace.h`). Everything else here is the platform,
taken from CS-1 (which stands on Dinghy, SLOOP and Felucca), with the few changes listed below.

## Build

```bash
python3 tools/fm1/build.py --release 0.9.5   # build/fm1/ragana-0.9.5.fwsc, identity FM-1_960
python3 tools/fm1/build.py                   # build/fm1/ragana.fwsc, version 0.0
```

It needs:
- JieLi's Linux toolchain (clang 4.0.1 for pi32v2) in `~/.jieli/toolchain` (or `JIELI_TOOLCHAIN`);
- the JieLi AC79 SDK (`AC79NN_SDK_V1.2.1_2023-12-13`) in `~/fw-AC79_AIoT_SDK` (or `AC79_SDK`, or `--sdk`): three of
  its files go into the package;
- on a Mac, a container runtime that runs linux/amd64 (colima with Rosetta: `colima start --vm-type vz
  --vz-rosetta`; `DOCKER_CONFIG` defaults to `~/.jieli/docker`).

`tools/fm1/gen_sense.py` makes `gen/sense_tables.h`. Install the package with
[M-Flasher](https://github.com/jvitkauskas/m-flasher) (see the main README).

The build checks what Felucca and CS-1 check:
- the entry at the XIP address;
- no code in RAM calling out of it;
- no reference to the chip's ROM;
- no float or 64-bit division helper (the build has no libgcc);
- no 64-bit multiply beside a load (a CPU fault: the core's multiplies are out of line, `M2K_MUL_OUT`);
- the sizes: the image within the app slot (581 KB), `.data + .bss` within 96 KiB, the pool within 336 KiB.

## How it runs

- **Two cores.** The second core (CS-1's audio worker) renders part of each 16-sample block. `DUAL=0` in the
  environment builds for one core.
- **The sound.** The core runs in the main loop and renders ahead into a ring; the audio interrupt only copies it
  out.
- **The screen.** The core's frame goes to the panel as RGB565, in 8-line strips where it changed, one strip a pass.
- **The panel.** The platform's buttons, encoders and 27 keys are mapped onto the core's (`m2k.h`). MASTER is the
  platform's output level.
- **MIDI in.** USB-MIDI and the TRS jack, into `m2k_midi_from`. The jack's messages arrive on cable 1 (`MIDI_TRS`),
  so GLO > MIDI can take notes and CCs from either or both; THRU sends the jack's messages out over USB.
- **The store.** Patterns and presets are a stream (`m2k_fw_store_put` / `_get`) in the last 128 KiB of the data
  area, `0xC0000`..`0xE0000`, written a 4 KiB sector at a time with its header (magic, length, CRC-32) last, so a save
  cut short reads as none. SAVE writes only while the sequencer is stopped. Another firmware's data in that region
  is overwritten.
- **The link** (`m2k_link.c`): the store can be read and written over USB-MIDI SysEx,
  `F0 7D 'M' '2' 'K' cmd pack7(body) F7`, only while the sequencer is stopped.
- **Updates and rescue.** The update entry, the USB rescue (hold OCT− at power-on) and the boot guard (two failed
  boots start the rescue) are the platform's, so an installer reaches the FM-1 whatever the app does.

## Changed from the platform

- `hal/fm1_lcd_hw.h` `fm1_lcd_done`, `src/lcd.c` `lcd_idle`: a transfer's end without waiting for it.
- `src/platform.c`: `BANK_AT` / `BANK_LEN` and `CV_MAX` can be set by the app; an app's SysEx hook (`APP_SYSEX`)
  sees each frame before the update entry does.
- `src/sense.c`: its tables from `gen/sense_tables.h` (generated here) in place of CS-1's.
- **The flash chip:** `hal/fm1_flash.h` `FL_JEDEC_OK` accepts the Puya (`0x856014`) and the UC25HQ80 (`0xB36014`). Any
  other id writes nothing and is shown at power-on and in the USB rescue. Slow erases and writes get longer timeouts,
  then a reset and one retry.
- **The update screen:** `src/upd_screen.c`, drawn through `src/lcd.c` alone; the update loader (`loader/loader.c`)
  sets up the panel itself and shows its progress. `build.py` gives the loader the version (`APP_VER`).

## Whose is what

GPL-3.0-only.
- The core and the glue: RAGANA, built on [MONO2K](https://github.com/InigoHernandez/mono2k) by Inigo Hernandez.
- The platform: Leo Kuroshita, Hügelton Instruments ([Felucca](https://github.com/hugelton/Felucca)), with
  [SLOOP](https://github.com/isod89/sloop-fm1)'s changes (isod89).
- The wiring `src/platform.c`: zvenson ([Dinghy](https://github.com/zvenson/dinghy)).
- The second core as an audio worker (`hal/fm1_multicore.h`, `src/audio_worker.h`): PatttF
  ([FM-106](https://github.com/patttf/fm-106)).
- MIDI IN on TRS (`src/midi_uart.c`): Felucca, as FM-106 adapted it.
- The keys' sensing (`src/sense.c`, the analog rows in `hal/fm1_input.h`, `fm1_adc.h`): Charles Vestal
  ([fm1-velocity](https://github.com/charlesvestal/fm1-velocity)).
- All of it as gathered in [CS-1](https://github.com/twochannels/CS-1) (twochannels), whose licensing notes are kept
  in `LICENSES/CS-1-LICENSING.md`.
- The package builder `tools/fm1/fm1pkg_make.py` and `lz4blk.py`: Felucca's, unchanged. `tools/fm1/build.py` follows
  CS-1's.

Third party:
- the Terminus font (`gen/felucca_font.h`, SIL OFL 1.1, `LICENSES/Terminus-OFL-1.1.txt`);
- the JieLi AC79 SDK's `uboot.boot`, `cfg_tool.bin`, `eq_cfg_hw.bin`, read from the SDK at build time into the
  package (Apache-2.0, `LICENSES/Apache-2.0.txt`; none of them are in this tree).

M-VAVE and FM-1 are their owners' marks. RAGANA is not made or endorsed by M-VAVE.
