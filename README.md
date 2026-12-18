# Quell

Quell is a resonance suppressor VST3 plug-in. It finds the frequencies that stick out of a sound (harsh whistles in leads, ringing drums, boxy pads, piercing effects) and turns down only those, moment by moment, leaving the rest of the signal alone.

![Quell with Hard mode and the sidechain switched on](screenshot.png)

- Works without setting a threshold: it compares the spectrum with its own smoothed shape, so it behaves the same on quiet and loud material (Soft mode).
- Left/right or mid/side processing, with stereo link and balance.
- External sidechain: remove from one track whatever is resonant in another.
- An editable sensitivity curve and processing range, drawn on a live analyser.

Version 1.1.0. Built with [JUCE](https://juce.com) 9 and CMake.

## Status

| What | State |
|---|---|
| macOS on Apple Silicon | Built and tested (see [Tests](#tests)) |
| macOS on Intel | Should build, not tried |
| Windows, Linux | Not tried. The plug-in code is plain JUCE, so it will probably build; the installer script is macOS only |
| Formats | VST3 only |
| Real-world use | Loaded and run through a test host. Not yet used in a DAW session, and the mouse interaction in the graph has not been tried by hand |

## Download

A ready-made installer for Apple Silicon Macs is on the [releases page](https://github.com/goutamadwant/Quell/releases/latest). It installs `Quell.vst3` into `/Library/Audio/Plug-Ins/VST3` and asks for an admin password.

The installer is **not signed or notarized by Apple**, so macOS blocks it after a browser download. To open it, clear the download flag first:

```bash
xattr -d com.apple.quarantine ~/Downloads/Quell-1.1.0.pkg
```

Only do this for a file you got from this repository's releases page. If you would rather not, build from source as described next; a plug-in you build yourself triggers no warning.

## Build it on a Mac

### What you need

1. **Apple's command line tools** (the compiler). Full Xcode is not required.
   ```bash
   xcode-select --install
   ```
2. **CMake 3.22 or newer** and **git**. With [Homebrew](https://brew.sh):
   ```bash
   brew install cmake git
   ```

### Get the code and build

```bash
git clone https://github.com/goutamadwant/Quell.git
cd Quell
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 8
```

The first `cmake` command downloads JUCE 9.0.7 (about 130 MB) into the `build` folder, so it needs an internet connection and takes a minute or two. The build itself takes a few minutes.

The plug-in ends up here:

```
build/Quell_artefacts/Release/VST3/Quell.vst3
```

### Install it

Copy the plug-in into your VST3 folder, then rescan plug-ins in your DAW:

```bash
mkdir -p ~/Library/Audio/Plug-Ins/VST3
cp -R build/Quell_artefacts/Release/VST3/Quell.vst3 ~/Library/Audio/Plug-Ins/VST3/
```

Or let the build do it every time, by configuring with this option:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DQUELL_COPY_AFTER_BUILD=ON
cmake --build build -j 8
```

Because you built it on the same Mac, macOS shows no security warning. In the DAW it appears as **Quell** by "Quell Audio", under Fx / Dynamics / EQ.

### Check that it works

```bash
./build/quell_engine_test
./build/QuellHostTest_artefacts/Release/QuellHostTest "$PWD/build/Quell_artefacts/Release/VST3/Quell.vst3"
```

Both should end with `ALL PASSED`. See [Tests](#tests) for what they cover.

### Build options

| Option | Default | Meaning |
|---|---|---|
| `-DQUELL_COPY_AFTER_BUILD=ON` | `OFF` | Copy the plug-in into `~/Library/Audio/Plug-Ins/VST3` after each build (macOS) |
| `-DQUELL_BUILD_TOOLS=OFF` | `ON` | Skip the snapshot tool and the host test (faster build) |
| `-DQUELL_JUCE_TAG=9.0.7` | `9.0.7` | JUCE version to download |
| `-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"` | this Mac's | Build a universal binary |

If a folder named `JUCE` containing a JUCE checkout sits next to `CMakeLists.txt`, it is used and nothing is downloaded.

## Using Quell

### Suppression

| Control | What it does |
|---|---|
| **Depth** | How much is removed. Start around 50 % and adjust by ear |
| **Sharpness** | Width of the cuts. Low is broad and gentle, high is narrow and surgical |
| **Selectivity** | How far something must stick out before it counts as a resonance. Low treats nearly everything, high only the worst offenders |
| **Soft / Hard** | Soft is level independent. Hard scales the reduction with input level: loud material is reduced more, and material below about -48 dBFS is left alone |

### Timing

| Control | What it does |
|---|---|
| **Attack** | How quickly the reduction clamps down (0 to 200 ms) |
| **Release** | How quickly it lets go (10 to 1000 ms) |

### Stereo

| Control | What it does |
|---|---|
| **Stereo / Mid-Side** | Process left and right, or mid and side |
| **Link** | How much the two channels share their reduction. 100 % keeps the stereo image fixed |
| **Balance** | Bias the processing towards left or right (or mid or side) |

On a mono track the stereo controls are disabled.

### Output

| Control | What it does |
|---|---|
| **Mix** | Dry/wet blend |
| **Trim** | Output gain, -24 to +24 dB |
| **Delta** | Hear only what is being removed. Useful for setting Depth |
| **Bypass** | Latency-matched bypass, also driven by the host's own bypass |

### The graph

- **Grey area:** the input spectrum.
- **Coral shape hanging from the top:** the reduction being applied right now. The scale on the right is in dB.
- **Teal curve with four numbered nodes:** sensitivity. Drag a node up to make Quell work harder around that frequency, down to make it back off. Scroll over a node to change its width. Double-click to reset it.
- **Two vertical handles at the sides:** the processing range. Drag them in to leave the lows or highs untouched. Double-click to reset.
- **Amber line:** the sidechain signal, shown while the sidechain is in use.

Every knob's value can be typed in by clicking the number under it, and double-clicking a knob resets it.

### Sidechain

Press **Sidechain** and route another track to Quell's sidechain input in your DAW. Quell then looks for resonances in the sidechain signal and removes them from the track it sits on. For example, key a pad from a vocal so the pad makes room where the vocal is strongest. If nothing is routed to the sidechain, Quell analyses its own input as usual.

How to route a sidechain depends on the DAW; look for "sidechain" in the plug-in window's header or the track's routing.

### Things to know

- **Latency.** Quell delays the signal by one analysis window: 2048 samples at 44.1/48 kHz (about 43 ms), 4096 at 88.2/96 kHz, 8192 at 176.4/192 kHz. It reports this to the host, which compensates automatically, but it makes Quell unsuitable for live monitoring.
- **Isolated high notes.** A single pure tone with nothing around it looks like a resonance. A lead playing around 1 to 2 kHz loses roughly 6 dB on its fundamental at the default settings. Raise Selectivity, or pull a node down over that area.
- **CPU.** About 3 % of one core for a stereo instance at 48 kHz on an M1 Pro, about 11 % at 192 kHz.

## How it works

The DSP lives in one header with no JUCE dependency: [Source/dsp/ResonanceEngine.h](Source/dsp/ResonanceEngine.h). For every analysis frame (Hann window, 75 % overlap) and each channel:

1. Take the power spectrum of the detection signal (the input, or the sidechain).
2. Smooth it across frequency by a fraction of an octave. Sharpness sets the width, from 1/4 octave to 1/32 octave. This is the "detail" spectrum.
3. Take a running maximum of that over ±1/6 octave. This bridges the gaps between the harmonics of a pitched sound, so an evenly spaced harmonic series is not mistaken for a row of resonances.
4. Average the result over 1.5 octaves to get the expected envelope, then re-estimate it with the peaks clamped, so a resonance does not hide itself by lifting its own reference.
5. The excess of detail over envelope, in dB, is how much each frequency sticks out. Anything above the Selectivity threshold is reduced in proportion to Depth, the sensitivity curve, the range and the balance. In Hard mode the amount is also scaled by the frame's level.
6. Apply the stereo link, then attack and release per frequency bin, then a light smoothing across frequency.
7. Multiply the spectrum by the resulting gain curve and resynthesise with overlap-add. The gains are real, so the filtering adds no phase shift.

In mid/side mode the conversion happens in the frequency domain, so switching modes while audio is playing does not click.

## Project layout

```
CMakeLists.txt               build definition
Source/
  dsp/ResonanceEngine.h      the whole algorithm, framework independent
  PluginProcessor.h/.cpp     parameters, buses, state, glue to the host
  PluginEditor.h/.cpp        the user interface
Tests/
  engine_test.cpp            offline DSP tests (no JUCE needed)
Tools/
  host_test.cpp              loads the built .vst3 through a VST3 host, like a DAW would
  snapshot.cpp               renders the editor to a PNG
installer/
  make_installer.sh          builds the macOS installer package
```

## Tests

`quell_engine_test` runs 19 checks on the DSP alone. The measurements at default settings:

| Check | Result |
|---|---|
| Depth at 0 | Output equals the input delayed by the latency |
| A ringing 3 kHz resonance in noise | Reduced 6.3 dB; 1 kHz and 9 kHz change by 0.3 dB or less |
| A saw wave with one harmonic boosted 15 dB | That harmonic reduced 6.1 dB, the others untouched |
| A resonance only in the side channel, mid/side mode, unlinked | Side reduced 6.4 dB, mid changes 0.4 dB |
| Processed signal plus Delta signal | Adds back up to the input |
| Soft mode at -6 dB and at -46 dB | Same reduction (6.0 dB) at both levels |
| Hard mode at the same two levels | 8.9 dB when loud, none when quiet |
| Sidechain carrying a 3 kHz resonance, flat noise on the main input | Main reduced 6.1 dB at 3 kHz, 0.2 dB change at 1 kHz |
| Sidechain switched off, or on with nothing connected | No reduction |

It can also be built on its own, without CMake or JUCE:

```bash
clang++ -std=c++17 -O2 Tests/engine_test.cpp -o engine_test && ./engine_test
```

`QuellHostTest` loads the built plug-in through JUCE's VST3 host and runs 13 checks: the scan finds it, it instantiates with 28 parameters and a sidechain bus, audio passes through with and without the sidechain, parameters survive a save and restore, and the editor opens.

`QuellSnapshot` renders the editor to a PNG, which is how `screenshot.png` was made:

```bash
./build/QuellSnapshot_artefacts/Release/QuellSnapshot screenshot.png sc
```

The last argument is optional: `ms` shows mid/side mode, `sc` shows the sidechain with Hard mode.

## Making an installer

After building:

```bash
./installer/make_installer.sh
```

This writes `dist/Quell-<version>.pkg`, which installs the plug-in into `/Library/Audio/Plug-Ins/VST3` for all users and asks for an admin password.

**The package is unsigned unless you give the script an Apple Developer ID.** An unsigned package opens normally on the Mac that built it, and normally after a copy by USB drive or network share. If it arrives by AirDrop, a browser download, Mail or Messages, macOS flags it and Gatekeeper refuses to open it. To clear the flag:

```bash
xattr -d com.apple.quarantine Quell-1.1.0.pkg
```

For a package that installs anywhere with no warning, you need a paid Apple Developer account. Store notary credentials once with `xcrun notarytool store-credentials`, then run:

```bash
DEV_ID_APP="Developer ID Application: Your Name (TEAMID)" \
DEV_ID_INSTALLER="Developer ID Installer: Your Name (TEAMID)" \
NOTARY_PROFILE="your-profile-name" \
./installer/make_installer.sh
```

The script then signs the plug-in and the package, submits it to Apple for notarization and staples the result. This path has not been exercised, because no Developer ID was available when it was written.

Building from source on each Mac, as described above, avoids the whole question.

## Troubleshooting

| Problem | What to do |
|---|---|
| `cmake` fails while downloading JUCE | Check the internet connection and run the same command again |
| The DAW does not list Quell | Confirm `Quell.vst3` is in `~/Library/Audio/Plug-Ins/VST3` or `/Library/Audio/Plug-Ins/VST3`, then force a plug-in rescan. Note that Logic Pro does not load VST3 plug-ins |
| The DAW refuses to load it | Check the signature with `codesign --verify --deep --strict ~/Library/Audio/Plug-Ins/VST3/Quell.vst3`. If it reports a problem, rebuild and copy the plug-in again |
| Two copies show up, or an old version loads | Remove the copy you do not want from one of the two VST3 folders above |
| Sound arrives late when playing live | That is the latency described above. Use Quell on playback and mixing, not on a monitored input |

## Licensing

Quell is free software, released under the [GNU Affero General Public License, version 3](LICENSE). You may use, study, change and share it, provided that anything you distribute that is built from it is released under the same licence with its source code.

JUCE, which Quell is built on, is dual licensed: free under the AGPLv3, or under a paid commercial licence. The AGPLv3 is what this project uses. Distributing a closed-source build would need both a commercial JUCE licence and permission from Quell's author. See the [JUCE licence terms](https://github.com/juce-framework/JUCE/blob/master/LICENSE.md). VST is a trademark of Steinberg Media Technologies GmbH.
