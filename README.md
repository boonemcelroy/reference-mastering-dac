# Reference Mastering DAC

![The plugin's window](Docs/plugin-window.png)

**DA-2 Mastering DAC 1.1.1**, a VST3, Audio Unit and standalone plugin for Windows, macOS and Linux.

A plugin that puts your mix through a model of a classic late-1990s two-channel mastering converter. Insert it last on the master and listen. The only control is a switch for the [input word](#input-word).

This is an independent project. It is not made, endorsed or supported by the maker of the hardware.

## Contents

- [Download](#download)
- [Install](#install)
- [What is known and what is inferred](#what-is-known-and-what-is-inferred)
- [Input word](#input-word)
- [Signal path](#signal-path)
- [Measured against the published figures](#measured-against-the-published-figures)
- [What it does not do](#what-it-does-not-do)
- [Testing status](#testing-status)
- [Build from source](#build-from-source)
- [Repository layout](#repository-layout)
- [Parts list, one channel](#parts-list-one-channel)
- [Sources](#sources)
- [Licences](#licences)

## Download

| System | File | Format |
|---|---|---|
| Windows, 64-bit | [DA-2-Mastering-DAC-Windows.zip](Downloads/DA-2-Mastering-DAC-Windows.zip) | VST3 |
| Linux, x86-64 | [DA-2-Mastering-DAC-Linux.zip](Downloads/DA-2-Mastering-DAC-Linux.zip) | VST3 |
| macOS | [Build it with one double-click](#macos) | Audio Unit and VST3 |

The ready-made plugins are not code-signed, so Windows may warn about them.

## Install

### Windows

Unzip the download and copy the whole `DA-2 Mastering DAC.vst3` folder to `C:\Program Files\Common Files\VST3`.

### macOS

Install Xcode and [CMake](https://cmake.org/download), [download this repository](../../archive/HEAD.zip), then double-click `build-mac.command`. It builds the Audio Unit and VST3 and installs them for the current user.

### Linux

Unzip the download and copy the `DA-2 Mastering DAC.vst3` folder to `~/.vst3`.

### Pyramix

1. Install the Windows plugin as above, then start Pyramix. It scans that folder at launch.
2. If the plugin does not appear, open Settings > All Settings > Mixer > VST Plug-ins, show the available plugins, and choose Scan VST3 plug-ins from the Update menu.
3. Insert it last on the stereo mix bus, before the final dither.
4. If a MassCore system reports VST core peaks, raise the VST Engine Buffer size in the settings.

In a DSD project the mixer runs at DXD, so the DXD notes in this file apply. Merging's documentation says VST3 plugins are not available in Render > Effects Rack.

## What is known and what is inferred

No public schematic or service manual for the hardware was found (December 2026), nor any source that identifies its converter chip. The maker's own 1998 advertisement calls it only a "proprietary D/A conversion system". So this is not a trace of the real circuit board.

- **Published by the maker:** distortion, dynamic range, crosstalk, output impedance, output level range, jitter and clock-recovery behaviour. The model is held to these.
- **Printed on the front panel:** the output level settings. The model sits at +18 dBu.
- **Inferred:** every resistor and capacitor value except the output build-outs, the op-amp figures, the digital filter shape and the exact split between second and third harmonic. These are period-typical choices that make the whole meet the published figures.

If you have a service manual, a board photo or an analyser sweep of a real unit, the values are all in [Components.h](Source/Components.h), and the response, noise, distortion and impedance follow from them.

## Input word

The switch under the panel sets what reaches the converter. The hardware has no such switch.

| Setting | What it does |
|---|---|
| **Full resolution** (default) | Your session's 32-bit or 64-bit floating-point samples go in exactly as they are. Nothing is rounded to a shorter word. |
| **24-bit dithered** | The mix is reduced to 24 bits with TPDF dither, the word length the hardware's digital inputs carry. |

All processing after the input runs in 64-bit floating point in both settings, and the result goes back in the host's own 32-bit or 64-bit float format. Both settings clip at 0 dBFS, as a digital input does, and have the same level, latency and total noise.

Dither was chosen over plain truncation because the maker publishes linearity within 3 dB at -144 dBFS. That is below the last bit of a 24-bit word, where an undithered word cannot carry a tone faithfully.

Expect no audible difference. The 24-bit word adds noise about 30 dB below the converter's own, which is set by the published dynamic range.

The setting is saved with your session and can be automated. Sessions saved with version 1.0 open at full resolution.

## Signal path

1. **Digital input.** Full resolution, or 24 bits with dither, as set by the switch. Peaks over 0 dBFS clip.
2. **Digital filter.** Linear phase, 8 times oversampled at 44.1 and 48 kHz.
3. **Clock.** 18 ps RMS of jitter shaped by an 80 Hz clock-recovery loop, shared by both channels.
4. **Converter core.** Static nonlinearity and noise at the level of the published limits. No specific chip is simulated.
5. **Analogue stage.** 30 resistors and capacitors and 5 op-amps, solved as a circuit on every oversampled step, with slew-limited op-amps and different component tolerances left and right.

The result returns to your session at unity gain with latency reported to the host (139 samples at 48 kHz, 13 at DXD).

## Measured against the published figures

| | Published | This plugin |
|---|---|---|
| THD+N, 997 Hz, 0 dBFS | below -104 dB | -105.0 dB |
| Dynamic range, unweighted | above 111 dB | 111.6 dB |
| Intermodulation, 19 + 20 kHz | below -90 dB | -116 dB |
| Crosstalk at 20 kHz | below -100 dB | -110 dB |
| Linearity at -144 dBFS | within 3 dB | within 0.01 dB |
| Output impedance, differential | 47 Ω | 46.8 Ω |
| Output impedance, single-ended | 24 Ω | 23.4 Ω |
| Level at 20 kHz relative to 1 kHz | not published | -0.07 dB |

Distortion, dynamic range and linearity were measured at both input word settings and agree to the precision shown. The other rows were measured at full resolution. At full resolution a tone at -180 dBFS, far below the last bit of a 24-bit word, passes with its level intact to within 0.001 dB.

Dynamic range is measured with a -60 dBFS tone. The analogue stage was also built in ngspice from the same parts list: the frequency responses agree to 1e-11, and a full-level 10 kHz sine agrees to 0.06% RMS.

At DXD (352.8 kHz) the plugin follows the circuit's own response to within 0.02 dB up to 100 kHz. That response is -0.9 dB at 40 kHz, -3.3 dB at 60 kHz and -10 dB at 100 kHz.

How to read the table: distortion, noise, crosstalk, impedance and jitter were tuned to land inside the published limits, so those rows confirm the tuning rather than predict the hardware. Published figures are limits, not measurements of a particular unit. The model has not been compared with a real unit.

## What it does not do

- The hardware's extended-range decoding of specially encoded 16-bit masters, its mute, polarity and input switches, and de-emphasis are not included, because the panel is a picture and its buttons do nothing.
- Sample rates above 96 kHz, DXD included, are accepted, but the hardware never ran at them. At DXD there is no digital filter in the path and the ultrasonic roll-off comes from the inferred analogue filter.
- The effect is very small by design. The hardware was built to be transparent, and so is this.

## Testing status

- The Windows and Linux plugins were run in a small test host, on Linux and under Wine. They have not been tested in a commercial DAW, Pyramix included.
- The ready-made Windows plugin was cross-compiled from Linux with JUCE 7.0.12, because JUCE 8 no longer supports that compiler. The Linux plugin, and any build from this source with the default settings, uses JUCE 8.0.4.
- The model has not been compared with a real unit.

## Build from source

You need CMake 3.22 or later, a C++17 compiler and, unless you point `JUCE_DIR` at a local JUCE checkout, an internet connection. CMake downloads JUCE 8.0.4 itself.

```sh
git clone https://github.com/boonemcelroy/reference-mastering-dac.git
cd reference-mastering-dac
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target DA2Mastering_All --parallel
```

The plugins are written to `build/DA2Mastering_artefacts/Release`. On Linux, the packages to install first are listed in [build.yml](.github/workflows/build.yml).

**Automatic builds.** GitHub builds all three systems on every push. Open a finished run on the [Actions page](../../actions) to download its files; you need to be signed in to GitHub.

**Bench tests.** `Tests/measure.py` prints the model's figures. It needs numpy, scipy and ngspice:

```sh
cmake --build build --config Release --target render
python3 Tests/measure.py build/render results
```

With Visual Studio or Xcode, the program is in `build/Release` instead.

**Host test.** The `hosttest` target loads the built VST3 as a DAW would, runs audio through it at 44.1 to 384 kHz, checks the input word switch and saves a picture of its window: `hosttest <plugin.vst3> <screenshot.png>`.

**Front panel.** The panel is modelled and rendered in Blender. To render it again, see the top of [faceplate.py](Faceplate/faceplate.py).

## Repository layout

| Path | Contents |
|---|---|
| `Source/Components.h` | Every resistor, capacitor and op-amp, with its value and whether it is documented or inferred |
| `Source/CircuitSolver.h` | Solves the analogue circuit on each oversampled step |
| `Source/Converter.h` | The complete converter: input word, digital filter, clock, core and analogue stage |
| `Source/HalfBand.h` | Half-band filters used for oversampling |
| `Source/WarpCorrection.h` | Corrects the ultrasonic response at DXD |
| `Source/Plugin.*`, `Source/Editor.*` | The plugin itself and its window |
| `Assets/` | Rendered front panel and lamp positions |
| `Faceplate/` | Blender scene, render script and fonts |
| `Tests/` | Bench tests and host test |
| `Docs/` | Pictures and the Windows-from-Linux toolchain file |
| `Downloads/` | Ready-made Windows and Linux plugins |
| `build-mac.command` | Builds and installs on a Mac |

## Parts list, one channel

| Ref | Value | Basis | Role |
|---|---|---|---|
| R1 | 2.61 kΩ | inferred | Filter input, inverting leg (includes converter output resistance) |
| R2 | 2.61 kΩ | inferred | Filter input, non-inverting leg (includes converter output resistance) |
| R3 | 576 Ω | inferred | Filter series, inverting leg |
| R4 | 576 Ω | inferred | Filter series, non-inverting leg |
| R5 | 2.61 kΩ | inferred | Filter feedback |
| R6 | 2.61 kΩ | inferred | Filter feedback mirror |
| C1 | 4.7 nF | inferred | Filter shunt, inverting leg, polypropylene |
| C2 | 4.7 nF | inferred | Filter shunt, non-inverting leg, polypropylene |
| C3 | 1 nF | inferred | Filter integrator, C0G |
| C4 | 1 nF | inferred | Filter integrator mirror, C0G |
| R7 | 2.05 kΩ | inferred | Gain stage input |
| R8 | 10 kΩ | inferred | Gain stage feedback |
| C5 | 47 pF | inferred | Gain stage compensation, C0G |
| R9 | 221 kΩ | inferred | Servo injection |
| R10 | 100 kΩ | inferred | Servo sense |
| R11 | 100 kΩ | inferred | Servo reference |
| C6 | 680 nF | inferred | Servo integrator, polyester |
| C7 | 680 nF | inferred | Servo integrator, polyester |
| R12 | 684 Ω | inferred | Attenuator upper arm |
| R13 | 316 Ω | inferred | Attenuator lower arm |
| R14 | 4.99 kΩ | inferred | Inverter input |
| R15 | 4.99 kΩ | inferred | Inverter feedback |
| C8 | 22 pF | inferred | Inverter compensation, C0G |
| R16 | 23.5 Ω | documented | Hot build-out: half of the published 47 ohm differential impedance |
| R17 | 23.5 Ω | documented | Cold build-out: half of the published 47 ohm differential impedance |
| C9 | 100 pF | inferred | Hot RF suppression |
| C10 | 100 pF | inferred | Cold RF suppression |
| RL | 10 kΩ | external | Bridging input of the next device |
| CL | 1 nF | external | Ten metres of balanced cable |
| CX | 0.024 pF | external | Board capacitance from the other channel, set inside the published crosstalk limit |

| Ref | Bandwidth | Slew rate | Noise | Role |
|---|---|---|---|---|
| U1 | 10 MHz | 9 V/µs | 5 nV/√Hz | Reconstruction filter |
| U2 | 10 MHz | 9 V/µs | 5 nV/√Hz | Gain stage |
| U3 | 3 MHz | 13 V/µs | 18 nV/√Hz | DC servo, FET input |
| U4 | 10 MHz | 9 V/µs | 5 nV/√Hz | Hot output driver |
| U5 | 10 MHz | 9 V/µs | 5 nV/√Hz | Cold output driver |

"External" parts are the cable and the next device's input, plus the stray capacitance that causes crosstalk.

## Sources

- [Maker's technical specification](http://www.prismsound.com/music_recording/products_subs/da2/da2_spec.php)
- [Maker's product page](http://www.prismsound.com/music_recording/products_subs/da2/da2_home.php) and [front panel photograph](https://www.prismsound.com/music_recording/graphics/prod_photos/da2_fp2.jpg)
- [Retailer's copy of the specification](https://www.bhphotovideo.com/c/product/1419817-REG/prismsound_da_2_24_bit_96khz_d_a_converter.html), used for linearity, intermodulation and measurement bands
- [1998 advertisement in Studio Sound](https://www.worldradiohistory.com/Archive-All-Audio/Archive-Studio-Sound/90s/Studio-Sound-1998-03.pdf)
- [Merging's release notes on VST3 in Pyramix](https://www.merging.com/uploads/assets/Installers/HELIOS_X_1/Pyramix_v11.1.4/Pyramix_v11.1_Release_Notes.pdf), written for version 11.1
- [A 1998 converter datasheet](https://www.sowter.co.uk/dacinfo/CS4390.pdf), used only as a period reference for digital filter band edges

## Licences

- **This project's own code:** no licence has been chosen yet.
- **JUCE:** JUCE 8 is available under the [AGPLv3](https://www.gnu.org/licenses/agpl-3.0.en.html) or a [commercial JUCE licence](https://juce.com/legal/juce-8-licence/). The ready-made Windows plugin uses JUCE 7, which has [its own terms](https://github.com/juce-framework/JUCE/blob/7.0.12/LICENSE.md).
- **Fonts:** the panel lettering uses Nimbus Sans and Barlow Condensed. Their licences are in [Faceplate/fonts](Faceplate/fonts).

The panel keeps the hardware's model name and layout, but the centre is left blank and the maker's name and logo are not used. Those names belong to their owner and are used here only to identify the hardware being modelled.
