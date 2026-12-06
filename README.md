# The Lost Hertz for MPC

A data-loss insert effect for standalone Akai MPCs, with Lossy-style pedal controls and a real Opus codec stage.

![PEDAL page](docs/screenshots/the-lost-hertz.png)

* **Pedal face:** spectral loss, dropped and repeated packets, a band filter, a lo-fi reverb and a spectral freeze.
* **Codec stage:** the audio goes through the Opus codec, packet by packet. You set the bitrate, drop packets,
  change their order, add crunch and noise, and send re-encoded echoes back in.
* **Dip switches:** knob ramping (bounce or sweep, free or tempo-synced) and routing options.
* 57 parameters, 13 programs, four pages. The full manual is [docs/MANUAL.md](docs/MANUAL.md).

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

All other parameters stay at their default values (the program "Soft Rip").

## Pages and Q-Links

Four pages. Each Q-Link bank of four is one frame on the screen. Touch a control to select its bank.
PEDAL, HIDDEN and CODEC use columns: the top Q-Link turns the top control of the column. DIPS uses rows, because
its switches are a horizontal strip, as on a pedal.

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

| PEDAL | HIDDEN | CODEC | DIPS |
|---|---|---|---|
| ![](docs/skin-preview/The%20Lost%20Hertz%20-%20PEDAL.png) | ![](docs/skin-preview/The%20Lost%20Hertz%20-%20HIDDEN.png) | ![](docs/skin-preview/The%20Lost%20Hertz%20-%20CODEC.png) | ![](docs/skin-preview/The%20Lost%20Hertz%20-%20DIPS.png) |

## Tested on

| Version | Device | MPC OS | Date |
|---|---|---|---|
| 1.0.0 | MPC Key 61 | 3.10.1.12 | 2026-12-05 |

The same list is in [tested.json](tested.json). It was not tested on a 64-bit MPC or on an MPC Sample.

## Build from source

Put this folder in `<sdk>/plugins/` of Akai's MPC Plugin SDK, then run `python tools/build_all.py`.
It runs the engine tests, builds native + arm32 + arm64 with Zig, writes the skin, validates and runs host_sim.

## Contact

Found a bug? Open an issue here with the plugin version, your MPC model and MPC OS version.
Anything else: [support@greasy.wtf](mailto:support@greasy.wtf). Announcements:
[X @GreasyCratez](https://x.com/GreasyCratez) and [Instagram @greasy.wtf](https://instagram.com/greasy.wtf).
All GreasyCratez plugins: [greasy.wtf/?Cratez](https://greasy.wtf/?Cratez).

## Licence

MIT, Copyright (c) 2026 GreasyCratez ([LICENSE](LICENSE)).

* [Opus](https://opus-codec.org) 1.5.2 audio codec, in `third_party/opus`: BSD 3-clause licence, Copyright Xiph.Org,
  Skype Limited, Octasic, Jean-Marc Valin, Timothy B. Terriberry, CSIRO, Gregory Maxwell, Mark Borgerding,
  Erik de Castro Lopo, Mozilla, Amazon ([third_party/opus/COPYING](third_party/opus/COPYING)). The plugin folder
  carries this licence in `Content/LICENSES.txt`.
* MPC Plugin SDK framework by inMusic: MIT licence.
* Preview font Barlow Semi Condensed: SIL Open Font License ([tools/fonts/OFL.txt](tools/fonts/OFL.txt)). The font
  is used only for the offline previews, not in the plugin.
* The DSP, artwork and programs are original work. They use no code, graphics or data from another product.

## Changes

* **1.0.0** (2026-12-05): first release. Four pages (PEDAL, HIDDEN, CODEC, DIPS), 57 parameters, 13 programs.
