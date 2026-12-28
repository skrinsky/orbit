# Orbit

**Dynamic spatial sidechain for ambisonics.** Orbit uses one ambisonic scene (the **sidechain**) to
rotate another (the **main** scene): when the sidechain gets loud, the main scene turns *away* from
where the sidechain is coming from (Push), or *toward* it (Pull). Think sidechain ducking, but in space
instead of volume: for example, a pad that swings out of the way of every kick and swings back after.

Works with **AmbiX ambisonics from 1st to 7th order** (4 to 64 channels). VST3 and AU, macOS.

![Orbit](docs/orbit.png)

## Download

**[Download the latest release](https://github.com/skrinsky/orbit/releases/latest)** and get the
`Orbit-…-mac.zip` file.

You need:
- A Mac with macOS 11 or later (Intel or Apple silicon).
- **Reaper** (recommended). Orbit needs a host that can route many channels per track and a
  multichannel sidechain. Reaper handles every order, and most other hosts can't.
- Ambisonic material in **AmbiX** format (ACN order, SN3D), e.g. made with the
  [IEM Plug-in Suite](https://plugins.iem.at/) or [SPARTA](https://leomccormack.github.io/sparta-site/),
  and an ambisonic decoder to listen with (e.g. IEM BinauralDecoder).

## Install

1. Unzip the download.
2. Copy the plugins into your plugin folders (in Finder, press **Cmd+Shift+G** and paste the folder path):
   - `Orbit.vst3` → `~/Library/Audio/Plug-Ins/VST3/`
   - `Orbit.component` → `~/Library/Audio/Plug-Ins/Components/` (the AU version, optional)
3. **Allow the plugins to load.** Orbit isn't signed with a paid Apple developer certificate, so macOS
   blocks it at first (it may say the plugin "is damaged" or "can't be opened"). Open **Terminal**
   (Applications → Utilities), paste this line and press Return:

   ```
   xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/Orbit.vst3 ~/Library/Audio/Plug-Ins/Components/Orbit.component
   ```

   This only removes the "downloaded from the internet" flag from these two files. If you skipped the
   AU, you'll see a harmless "No such file" message for it.
4. In Reaper: **Options → Preferences → Plug-ins → VST → Re-scan**. Orbit appears under the
   manufacturer **summerk**.

To uninstall, delete the two files again.

## Set up in Reaper

Orbit sits on one track that carries **both scenes**: the main scene in the first half of the
track's channels, the sidechain in the second half.

| Order | Channels per scene | Orbit track channels | Main scene on | Sidechain on |
|---|---|---|---|---|
| 1st | 4 | 8 | 1–4 | 5–8 |
| 2nd | 9 | 18 | 1–9 | 10–18 |
| 3rd | 16 | 32 | 1–16 | 17–32 |
| 4th | 25 | 50 | 1–25 | 26–50 |
| 5th | 36 | 72 | 1–36 | 37–72 |
| 6th | 49 | 98 | 1–49 | 50–98 |
| 7th | 64 | 128 | 1–64 | 65–128 |

1. **Orbit track:** set its channel count (the track's **Route** button → "Track channels") to the
   number in the table, and add Orbit. Put the main scene on this track: as items, or as a send into
   channels 1–N.
2. **Sidechain:** on the sidechain's own track (e.g. an encoded kick), add a send to the Orbit track and
   map its channels **1–N onto the second half** (7th order: 1–64 → 65–128; 1st order: 1–4 → 5–8).
3. **Output:** Orbit outputs the rotated main scene on channels 1–N. Put your decoder after Orbit, on
   the same track or on a bus/master with at least N channels.

Use the same order for both scenes.

## Controls

| Control | What it does |
|---|---|
| **Threshold / Range** | Sidechain level where steering starts, and how many dB above it until full steering. The **SC** meter above the sphere shows the sidechain level. |
| **Depth** | How far the scene moves at full steering. |
| **Gain Atk / Rel** | How fast steering kicks in as the sidechain gets louder, and lets go as it gets quieter. |
| **Hold** | Keeps the scene fully turned for a while after each hit (e.g. while a kick rings out), then lets it swing back. |
| **Angle Atk / Rel** | How fast the scene swings out and back. |
| **Tempo Sync** | Sets Angle Rel and Hold in note values (1/16 to 4 bars) of the project tempo. |
| **Max Az / Max El** | Limits on turning (left/right) and tilting (up/down). |
| **Direction** | **Push** the scene away from the sidechain, or **Pull** it toward it. |
| **Virtual Points** | How many directions Orbit listens in. More = more precise, more CPU. 64 is plenty up to 4th order; use about 72 at 5th, 100 at 6th, 128 at 7th. |
| **Detect** | *Average* follows the overall direction of the sound (smooth). *Loudest* follows the strongest source (2nd order and up, more CPU). |

**The sphere:** orange = sidechain, ring = main scene before Orbit, cyan = after, yellow = target.
Drag to rotate the view, double-click to reset.

## Known limits

- Unsigned build: needs the Terminal step above.
- At high orders, *Loudest* with many virtual points is CPU-heavy (about 40% of a core at 7th order
  with 128 points). *Average* is much lighter.
- If the main scene is very diffuse (no clear direction), the steering can wander.
- Tested in Reaper on macOS. Logic isn't supported: it has no ambisonic track formats, and only
  Logic 12.4+ has multichannel AU sidechains (untested). Other hosts are untested.

## Build from source

Requirements: macOS, Xcode, and [JUCE 8](https://juce.com) in `~/JUCE` (the `.jucer` files look for
the modules in `~/JUCE/modules`).

```sh
# generate the Xcode project
~/JUCE/Projucer.app/Contents/MacOS/Projucer --resave OrbitHOA/OrbitHOA.jucer

# build (also installs into ~/Library/Audio/Plug-Ins)
xcodebuild -project OrbitHOA/Builds/MacOSX/OrbitHOA.xcodeproj -scheme "OrbitHOA - All" -configuration Release build

# package a release zip
OrbitHOA/dist/make_tester_zip.sh
```

Repository layout:
- `OrbitHOA/`: **Orbit**, the current plugin (1st to 7th order). Tests are in `OrbitHOA/Tests/`.
- `Orbit/`: **Orbit FOA**, the original 1st-order-only version, kept for older sessions.
- `HOA_PLAN.md`: design notes for the higher-order version.

## Licence

Orbit is free software under the **GNU Affero General Public License v3.0**; see [LICENSE](LICENSE).
It's built with [JUCE](https://juce.com), used under its AGPLv3 licence.
