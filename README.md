# The Lost Hertz for MPC

A data-loss insert effect for standalone Akai MPCs, with Lossy-style pedal controls and a real Opus codec stage.

![PEDAL page](docs/screenshots/the-lost-hertz.png)

* **Pedal face:** spectral loss, dropped and repeated packets, a band filter, a lo-fi reverb and a spectral freeze.
* **Codec stage:** the audio goes through the Opus codec, packet by packet. You set the bitrate, drop packets,
  change their order, add crunch and noise, and send re-encoded echoes back in.
* **Dip switches:** knob ramping (bounce or sweep, free or tempo-synced) and routing options.
* **BENT page (1.1.0):** the pedal's own board after a circuit bender got to it. Bit flips, frame-sync hits, a
  wounded CD, a hand-pushed laser sled, pre-echo, skip loops and a rewired spectrum. A BEND switch turns it all off
  and gives back the stock sound, bit for bit.
* 65 parameters, 17 programs, five pages. The full manual is [docs/MANUAL.md](docs/MANUAL.md).

Not affiliated with or endorsed by the makers of the original hardware.

## Requirements

* MPC OS 3.10.1 or later.
* On the MPC: **Menu > Preferences > Enhancements (Beta)**. Turn on **Enable Enhancements**, then
  **External Plugin Support**. Restart the MPC.

## Install

**With the OpenMPC Plugin Manager.** The [OpenMPC catalog](https://open-mpc.github.io/) lists The Lost Hertz (id
`the-lost-hertz`).

1. Install the Plugin Manager on the MPC once. Follow [Install the Plugin Manager](https://open-mpc.github.io/install.html).
2. Open the Plugin Manager on a Plugin track: **External VST Plugins > OpenMPC > Plugin Manager**.
3. Select The Lost Hertz, push **Apply**, and let the MPC restart.

**By hand.**

1. Download `The-Lost-Hertz-<version>-mpc-sdk.zip` from the [Releases](../../releases) page and unzip it.
2. Copy the folder `GreasyCratez - VST - The Lost Hertz` into the folder `VST2 Plugins` at the root of an MPC drive.
3. Restart the MPC.
4. On a track, add an insert effect: **External VST Plugins > GreasyCratez > The Lost Hertz**.

One folder works on all 32-bit and 64-bit MPCs. To remove the plugin, delete the folder.

## MPC Sample (Knob FX)

The Lost Hertz also runs on the MPC Sample as Knob FX. This was not tested on an MPC Sample.

1. Use firmware 1.4.0 or later.
2. Go to **MIDI Config > Dev Enhancements (Beta)** and turn on **Custom Plug-In Support**.
3. Put the MPC Sample in **SD Card Access** mode. Copy the plugin folder into `VST2 Plugins` on its microSD card.
4. Eject the card on the computer and leave SD Card Access mode. The effect is at the end of the **FX Select** list.

| Knob | Without SHIFT | With SHIFT |
|---|---|---|
| 1 | Loss | Speed |
| 2 | Bitrate | Filter |
| 3 | Mix | Verb |

All other parameters stay at their default values (the program "Soft Rip"). The BENT page is not on the MPC Sample:
BEND stays off there.

## Pages and Q-Links

Five pages. Each Q-Link bank of four is one frame on the screen. Touch a control to select its bank.
PEDAL, HIDDEN, CODEC and BENT use columns: the top Q-Link turns the top control of the column. DIPS uses rows,
because its switches are a horizontal strip, as on a pedal.

**PEDAL** (the pedal face; Program Mode Q-Links use the same banks)

| Bank 1 | Bank 2 | Bank 3 | Bank 4 |
|---|---|---|---|
| Filter | Global | Verb | Mix |
| Freq | Speed | Loss | Output |
| Slope | Packets | Mode | Gate |
| Freeze | Freeze Solid | Engage (BYPASS) | Codec |

**HIDDEN** (the same screen; the Q-Links drive the hidden options panel)

| Bank 1 | Bank 2 | Bank 3 | Bank 4 |
|---|---|---|---|
| Gate Thresh | Freezer | Verb Decay | Mix |
| Limit Thresh | Auto Gain | Loss Gain | Output |
| Stereo | Ramp Rate | Weighting | Gate |
| Input | - | - | Codec |

**CODEC**

| Bank 1 | Bank 2 | Bank 3 | Bank 4 |
|---|---|---|---|
| Bitrate | Drop | Crunch Freq | Regen |
| Bandwidth | Drop Mode | Crunch Width | Regen Time |
| Algorithm | Disorder | Noise | Regen Fdbk |
| Conceal | Crunch | Noise Color | Regen Sync |

**DIPS** (rows: each bank is four adjacent controls, left to right)

| Bank | Controls |
|---|---|
| 1 | Ramp Filter, Ramp Freq, Ramp Speed, Ramp Loss |
| 2 | Ramp Verb, Bounce, Sweep, Ramp Sync |
| 3 | MISO, Spread, Trails, Pre/Post |
| 4 | Slow, Invert, All Wet, Ramp Rate |

**BENT** (the circuit-bent board, F5; two columns, BEND at the bottom right)

| Bank 1 (left column) | Bank 2 (right column) |
|---|---|
| Bit Flip | Pre-Echo |
| Header Hit | Swing |
| Wound | Bins (NORM / FLIP / MIRR) |
| Sled | BEND |

BEND is the master: while it is off, the bend knobs do nothing and the output is bit-identical to 1.0.0. What each
bend does is in the [manual](docs/MANUAL.md#bent-page-the-board-after-a-circuit-bender-got-to-it). Board: maroon
solder mask, a bitten heart in the copper, REV GC-5.

| PEDAL | HIDDEN | CODEC |
|---|---|---|
| ![](docs/skin-preview/The%20Lost%20Hertz%20-%20PEDAL.png) | ![](docs/skin-preview/The%20Lost%20Hertz%20-%20HIDDEN.png) | ![](docs/skin-preview/The%20Lost%20Hertz%20-%20CODEC.png) |

| DIPS | BENT |
|---|---|
| ![](docs/skin-preview/The%20Lost%20Hertz%20-%20DIPS.png) | ![](docs/skin-preview/The%20Lost%20Hertz%20-%20BENT.png) |

## Tested on

| Version | Device | MPC OS | Date |
|---|---|---|---|
| 1.0.0 | MPC Key 61 | 3.10.1.12 | 2026-12-05 |
| 1.1.0 | MPC Key 61 | 3.10.1.12 | 2026-12-06 |
| 1.1.1 | MPC Key 61 | 3.10.1.12 | 2026-12-06 |
| 1.1.2 | MPC Key 61 | 3.10.1.12 | 2026-12-12 |
| 1.1.3 | MPC Key 61 | 3.11.0.12 | 2026-12-20 |

1.1.3 is the Greasy.wtf mark on the BENT page only (nothing else changed since 1.1.2, which ran on the Key 61 on 2026-12-12).

The same list is in [tested.json](tested.json). It was not tested on a 64-bit MPC or on an MPC Sample.

## CPU

Measured on the computer (`python tools/build_all.py bench`, 128-frame blocks at 44.1 kHz, one desktop core): the
default settings take about 2 % on average, everything on about 3.7 %. The BENT page with every bend turned up adds
no measurable load (3.68 % against 3.67 % for the same settings unbent). The [manual](docs/MANUAL.md#cpu) estimates
the load on a 32-bit MPC (5 to 9 %). Nothing was measured on an MPC.

## Build from source

Put this folder in `<sdk>/plugins/` of Akai's MPC Plugin SDK, then run `python tools/build_all.py`.
It runs the engine tests, builds the native plugin and renders every program through it (`tests/program_sweep.cpp`),
writes the skin and its previews, builds arm32 + arm64 with Zig, validates and runs host_sim.
`python tools/run_tests.py` runs the engine tests alone (including the BENT checks: BEND off bit-identical to the
stock engine, every bend bounded at full travel, each bend audible). Set `BUILD_JOBS=2` if the computer runs low on
memory while it compiles Opus. The BENT art uses the Windows fonts Bahnschrift and Consolas, so draw the skin on
Windows.

The look: a pink speckled pedal with white knobs, three toggles and two footswitches, beside a plum deck of hidden
options, on a wooden desk. The 3D pictures are checked in under `tools/chassis/`, so a build needs no Blender.
To change them, follow the four steps at the top of `tools/render_pedal.py`.

## Contact

Found a bug? Open an issue here with the plugin version, your MPC model and MPC OS version.
Anything else: [support@greasy.wtf](mailto:support@greasy.wtf). New releases and announcements:
[Discord](https://greasy.wtf/discord). Made something with it? We love being tagged:
[X @GreasyCratez](https://x.com/GreasyCratez) · [Instagram @greasy.wtf](https://instagram.com/greasy.wtf),
or post it in #show-and-tell on [Discord](https://greasy.wtf/discord).
All GreasyCratez plugins: [greasy.wtf/cratez](https://greasy.wtf/cratez) and [mpcplug.com](https://mpcplug.com).
The plugins are free. [Leave a tip](https://ko-fi.com/greazy).

## Licence

MIT, Copyright (c) 2026 GreasyCratez ([LICENSE](LICENSE)).

* [Opus](https://opus-codec.org) 1.5.2 audio codec, in `third_party/opus`: BSD 3-clause licence, Copyright Xiph.Org,
  Skype Limited, Octasic, Jean-Marc Valin, Timothy B. Terriberry, CSIRO, Gregory Maxwell, Mark Borgerding,
  Erik de Castro Lopo, Mozilla, Amazon ([third_party/opus/COPYING](third_party/opus/COPYING)). The plugin folder
  carries this licence in `Content/LICENSES.txt`.
* MPC Plugin SDK framework by inMusic: MIT licence.
* Preview font Barlow Semi Condensed: SIL Open Font License ([tools/fonts/OFL.txt](tools/fonts/OFL.txt)). The font
  is used only for the offline previews, not in the plugin.
* Marker font Sedgwick Ave (the notes on the BENT board, baked into its picture): SIL Open Font License
  ([tools/fonts/OFL-SedgwickAve.txt](tools/fonts/OFL-SedgwickAve.txt)).
* The BENT board is drawn by `tools/bent_board.py`, the GreasyCratez family's shared board (MIT, same copy in every
  GreasyCratez plugin), from this plugin's `tools/bent_spec.py`.
* The DSP, artwork and programs are original work. They use no code, graphics or data from another product.

## Changes

* **1.2.0** (2027-01-01): a new look. The pedal, the HIDDEN deck and the CODEC and DIPS panels are now 3D objects on the butcher-block desk, with rendered knobs, toggles, slides, footswitches, lamps and DIP switches. Same controls in the same places. BENT page, sound, parameters, presets, Q-Links unchanged. Tested on the MPC Key 61.
* **1.1.3** (2026-12-20): BENT page: the Greasy.wtf mark replaces the old crate logo. Sound, parameters, Q-Links unchanged.
* **1.1.2** (2026-12-12): picking a preset in the MPC's PRESET menu now moves the knobs on the screen to the preset's values. Before, the sound changed but the knobs kept showing the old settings. Sound and parameters unchanged.
* **1.1.1** (2026-12-06): Level-matched: switching it on no longer jumps in volume against the dry signal (Output +3 dB on Dial-Up Radio, +5 on Voicemail 2003, -3 to -2 on Bent: Bad Headers).
* **1.1.0** (2026-12-05): the BENT page (F5): eight parameters appended at the end (Bit Flip, Header Hit, Wound,
  Sled, Pre-Echo, Swing, Bins, Bend; ids `b_*`), four "Bent:" programs appended (17 in all). BEND off is
  bit-identical to 1.0.0. The existing pages, parameters, programs and the MPC Sample mapping are unchanged.
  New tests: the BENT checks in the engine test, and a program sweep of the real plugin library.
* **1.0.0** (2026-12-05): first release. Four pages (PEDAL, HIDDEN, CODEC, DIPS), 57 parameters, 13 programs.
