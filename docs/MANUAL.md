# The Lost Hertz: manual

Version 1.1.0. The Lost Hertz is a stereo insert effect for standalone MPCs. It damages audio in two ways:

* A spectral engine makes the errors of heavy data compression: holes in the spectrum, coarse steps, smeared
  attacks, and blocks of audio that are lost or repeated.
* A codec stage encodes and decodes the audio with the Opus codec. The effects (low bitrate, lost packets,
  packets out of order, re-encoded echoes) happen to real packets.

## Signal flow

```
IN -> INPUT gain -> [VERB, Pre] -> FREEZE -> FILTER -> PACKETS -> LOSS
   -> CODEC (crunch -> noise -> encode -> drop / repeat / disorder -> decode -> un-crunch) + REGEN
   -> LOSS GAIN -> LIMITER -> GATE -> [VERB, Post] -> MIX with the delayed dry signal -> OUTPUT -> OUT
```

The dry signal is delayed by the same time as the wet signal, so MIX does not cause comb filtering.

## Using the screen

* Drag a knob up or down to change it. Double-tap a knob to open the large editor.
* Tap a lever caption (for example **24 dB**) to select that position, or drag the lever.
* Tap a footswitch, slide switch or dip switch to change it.
* Touch a control to put its Q-Link bank on the four Q-Link knobs.
* The function keys select the pages: **PEDAL**, **HIDDEN**, **CODEC**, **DIPS**, **BENT**.

PEDAL and HIDDEN show the same screen. On PEDAL the Q-Links drive the pedal face (pink, left). On HIDDEN they drive
the hidden options panel (dark, right). You can touch all controls on both pages.

## PEDAL page: the pedal face

| Control | Range (default) | What it does |
|---|---|---|
| FILTER | 0 to 100 % (0 %) | Sets the width of the band filter. 0 % is no filter. A higher value makes the band narrower. |
| FREQ | 30 Hz to 18 kHz (735 Hz) | Sets the centre frequency of the band filter. |
| SLOPE | 6 dB, 24 dB, 96 dB (24 dB) | Sets the filter slope. 6 dB is gentle. 24 dB has a small resonance. 96 dB is hard, with a peak at the edge. |
| FREEZE | Off, On (Off) | Freezes the spectrum. Without Freeze Solid, the frozen sound refills slowly from the input. |
| GLOBAL | 0 to 100 % (100 %) | Scales the intensity of loss, filter, reverb and codec together. |
| SPEED | 0 to 100 % (50 %) | Sets how fast the damage changes. Low values smear the sound. High values break it up. It also sets the refill rate of the freeze. |
| PACKETS | Repeat, Clean, Loss (Clean) | Repeat fills lost blocks with held audio. Clean loses no blocks. Loss replaces lost blocks with silence. |
| SOLID FREEZE | Off, On (Off) | On: the freeze holds the sound without change. |
| VERB | 0 to 100 % (0 %) | Sets the level of the lo-fi reverb. With ALL WET on, it sets the dry/wet mix of the reverb. |
| LOSS | 0 to 100 % (50 %) | Sets the depth of the loss and packet effects, and how much of the spectrum they reach. |
| MODE | Inverse, Standard, Jitter (Standard) | Standard removes parts of the spectrum, as low-bitrate audio does. Inverse keeps only the parts that Standard removes. Jitter adds phase and clock errors. |
| BYPASS (Engage) | Off, On (On) | Turns the effect on and off. With TRAILS on, the reverb, regen and freeze tails continue after bypass. |

## HIDDEN page: the hidden options panel

| Control | Range (default) | What it does |
|---|---|---|
| GATE THRESH | -80 to 0 dB (-40 dB) | Sets the threshold of the gate. GATE must be on. |
| LIMITER (Limit Thresh) | -36 to 0 dB (0 dB) | Sets the threshold of the peak limiter on the wet signal. It has no make-up gain. Use LOSS GAIN to add level. |
| STEREO | Stereo, Joint, Mono (Stereo) | Stereo: each side gets its own damage. Joint: both sides lose the same parts. Mono: the spectral engine works in mono. |
| INPUT | -24 to +24 dB (0 dB) | Sets the gain before the effect. |
| FREEZER | 0 to 100 % (100 %) | Sets the balance between the live sound and the frozen sound while FREEZE is on. |
| AUTO GAIN | 0 to 100 % (50 %) | Adds level to make up for the level that the loss removes. |
| RAMP RATE | 0.05 to 10 Hz (1.4 s) | Sets the speed of the knob ramp (DIPS page). With SYNC on, it selects a note value from 8 bars to 1/16. |
| DECAY (Verb Decay) | 0 to 100 % (50 %) | Sets the length of the reverb tail. |
| LOSS GAIN | -36 to +36 dB (0 dB) | Sets the level of the wet signal. |
| WEIGHTING | Dark, Neutral, Bright (Neutral) | Selects which part of the spectrum the loss removes first. Dark keeps the low end. Bright keeps the high end. |
| MIX | 0 to 100 % (100 %) | Sets the dry/wet mix. |
| OUTPUT | -24 to +12 dB (0 dB) | Sets the output level. |
| GATE | Off, On (Off) | Turns on the gate. The gate mutes the wet signal below GATE THRESH. |
| CODEC | Off, On (On) | Turns on the Opus codec stage. |

MIX, OUTPUT, GATE and CODEC are Q-Link bank 4 on both the PEDAL page and the HIDDEN page.

## CODEC page

| Control | Range (default) | What it does |
|---|---|---|
| BITRATE | 2 to 128 kbps (16 kbps) | Sets the bitrate of the encoder. Low values remove detail. |
| BANDWIDTH | Auto, 4, 6, 8, 12, 20 kHz (Auto) | Limits the audio band of the encoder. Auto lets the encoder select. |
| ALGORITHM | Voice, Music (Voice) | Selects the encoder mode. Voice is a speech codec. Music uses less CPU. |
| CONCEAL | Off, On (On) | On: the decoder fills lost packets. Off: lost packets are silent gaps. |
| DROP | 0 to 100 % (0 %) | Sets the chance that a packet is lost. |
| DROP MODE | Random, Smooth, Repeat (Random) | Random: single losses. Smooth: losses come in waves. Repeat: the last good packet repeats. |
| DISORDER | 0 to 100 % (0 %) | Sets the chance that packets arrive in the wrong order. |
| CRUNCH | 0 to 100 % (0 %) | Boosts a band before the encoder and cuts it after the decoder. Only the encoder distortion stays. |
| CRUNCH FREQ | 60 Hz to 12 kHz (1000 Hz) | Sets the centre of the crunch band. |
| CRUNCH WIDTH | 0 to 100 % (50 %) | Sets the width of the crunch band. |
| NOISE | 0 to 100 % (0 %) | Adds gated noise to the encoder input. |
| NOISE COLOR | 0 to 100 % (50 %) | Sets the colour of the noise, from brown (0 %) to white (100 %). |
| REGEN | 0 to 100 % (0 %) | Sets the level of the echoes. Each echo goes through the codec again. |
| TIME (Regen Time) | 30 ms to 2 s (250 ms) | Sets the echo time. With TEMPO SYNC on, it selects a note value from 1/32 to 1 bar. |
| FEEDBACK (Regen Fdbk) | 0 to 100 % (40 %) | Sets how many echoes you hear. |
| TEMPO SYNC (Regen Sync) | Off, On (Off) | Locks the echo time to the MPC tempo. |

## DIPS page

**MOTION** dip switches select which knobs the ramp moves, and how.

| Switch | On |
|---|---|
| FILTER, FREQ, SPEED, LOSS, VERB | The ramp moves this knob. |
| BOUNCE | The knob moves up and down all the time. Off: the knob moves once each time the effect is engaged. |
| SWEEP | The knob moves toward the top of its range. Off: toward the bottom (Bottom, Top). |
| SYNC | RATE follows the MPC tempo. When the sequencer plays, the bounce follows the song position. |
| RATE | The same control as RAMP RATE on the HIDDEN page. |

**SETUP** dip switches change the routing.

| Switch | On |
|---|---|
| MISO | Mono in, stereo out: the input is summed to mono. |
| SPREAD | Packet drop-outs alternate between left and right. The reverb gets wider as VERB goes up. |
| TRAILS | Tails continue after bypass. |
| PRE/POST | Post: the reverb is at the end of the chain. Pre: the reverb is at the start and goes into the damage. |
| SLOW | Uses a frame four times longer. The sound is bigger and darker, and the delay increases by 70 ms. |
| INVERT | The filter cuts the band instead of passing it. |
| ALL WET | The reverb is 100 % wet. VERB becomes the dry/wet mix of the reverb. |

## BENT page: the board after a circuit bender got to it

The pedal's own circuit board, opened up and bent: a frame RAM, the codec chip and a CD transport with bodge wires,
clip leads and tape on them. Eight controls, in two Q-Link columns read top to bottom.

**BEND** (bottom right) is the master switch. While it is down (off), nothing on this page does anything and the
pedal sounds exactly as it does without the page: the output is bit-identical to version 1.0.0. Every bend knob at
0 % (shown as **Off**) is also the stock sound.

| Control | The bend on the board | What you hear |
|---|---|---|
| BIT FLIP | A bodge wire across two data lines of the frame RAM | Random bits of the spectrum flip: tonal blips and glassy shards. With CODEC on, random bits of the Opus packets flip too: the decoder garbles. |
| HEADER HIT | A finger on the codec's frame-sync pins | Frames are muted, or the previous frame repeats 1 to 4 times: a buzzing stutter. |
| WOUND | Tape stuck on the disc (a "wounded CD") | Error bursts of 2 to 20 frames that mute, repeat and jump back to a random point in the last 2 seconds. |
| SLED | The laser sled pushed by hand | The read point wanders up to 2 s behind "now" in uneven shoves: scrubbing, with hiss and a short smear at each shove. At 0 it springs back to "now". |
| PRE-ECHO | A trimmer on the window-switch line | Phases scatter across the analysis window, so the smear arrives before each attack, as in a transform codec. |
| SWING | The MUTE pin lifted and clipped | Short skip loops (30 to 180 ms) in a long-short pattern, with a click at every seam. |
| BINS | How the spectrum is wired back in | **NORM** is stock. **FLIP** reverses the bit order of the bins inside each band (a slight, inharmonic scramble). **MIRR** swaps highs and lows below 8 kHz: bass becomes fizz and fizz becomes rumble, and the sound gets quieter. |

Turning BEND off lets go of every loop, burst and jump at once.

While BEND is on and a bend feeds the codec, a level guard keeps the codec's output within about +4.5 dB of its
input. The voice codec can answer scrubbed or bit-flipped input with bursts far louder than what went in.

Sources for the bends: Nick Briz, databending; Nicolas Collins, "Hacking the CD Player" (eContact! 20.3); Yasunao
Tone's wounded CDs; the packet-loss concealment artefacts of voice-over-IP calls; pre-echo in transform codecs.

## Programs

| No. | Name | No. | Name |
|---|---|---|---|
| 1 | Soft Rip (the default settings) | 10 | Crunch Time |
| 2 | Burnt CD-R | 11 | Slow Tide |
| 3 | Dial-Up Radio | 12 | Voicemail 2003 |
| 4 | Bad Signal | 13 | Skipping Disc |
| 5 | Clock Slip | 14 | Bent: Wounded CD |
| 6 | Frozen Lake | 15 | Bent: Bad Headers |
| 7 | Generation Loss | 16 | Bent: Inside Out |
| 8 | Ghost Layer | 17 | Bent: Pushed Sled |
| 9 | Wrong Order | | |

Programs 14 to 17 turn BEND on.

## Procedures

**To get a low-bitrate phone sound:**

1. Load the program **Voicemail 2003**.
2. Turn BITRATE down to set the amount of damage.
3. Turn FILTER up to make the band narrower.

**To freeze a sound:**

1. Turn FREEZE on when the sound plays.
2. Turn SOLID FREEZE on to hold the sound without change.
3. Turn FREEZER down to add the live sound back.

**To make the packets drop out in time with the music:**

1. On the CODEC page, set DROP to 20 %.
2. Set DROP MODE to **Smooth**.
3. On the DIPS page, turn on LOSS, BOUNCE and SYNC.
4. Turn RATE to select a note value.

**To play pads through the effect with the shortest delay:**

1. Turn CODEC off.
2. Turn SLOW off.

## Delay (latency)

| Setting | Delay at 44.1 kHz |
|---|---|
| CODEC off | 1024 samples (23 ms) |
| CODEC on | 2296 samples (52 ms) |
| SLOW on | 3072 samples (70 ms) more |

The plugin tells the MPC its delay. When you change CODEC or SLOW, the delay changes and the audio stops for a short
time.

## CPU

The figures below are estimates from computer measurements. They are not measurements on an MPC.

| Setting | Approximate load on one core of a 32-bit MPC |
|---|---|
| CODEC off | 5 % |
| CODEC on, ALGORITHM Music | 6 % |
| CODEC on, ALGORITHM Voice (default) | 9 %, in short bursts every 20 ms |

If you hear clicks or the CPU meter is high:

1. Set ALGORITHM to **Music**, or turn CODEC off.
2. Set the MPC audio buffer to 128 or more.
3. Keep REGEN at 0 % when you do not use it. REGEN runs a second encoder.

The BENT page adds little: on the computer, every bend turned up cost about as much as the same settings unbent
(within the measurement noise).

64-bit MPCs have more CPU headroom. The encoder runs at its lowest effort setting to save CPU.

## Limits

* Effects get no MIDI on the MPC. The plugin sends no MIDI.
* At sample rates above 48 kHz, the codec stage works at a lower internal rate.
* The tail length is not reported to the MPC, because it changes with DECAY, FEEDBACK and FREEZE.
* On the MPC Sample, only the six Knob FX parameters can be changed. All other parameters stay at their defaults.
