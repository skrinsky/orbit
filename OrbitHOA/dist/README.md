# Orbit HOA — test build

Orbit HOA uses one ambisonic scene (the **sidechain**) to rotate another (the **main** scene):
when the sidechain gets loud, the main scene turns away from it (Push) or toward it (Pull).
It works with AmbiX ambisonics from 1st to 7th order.

This is a **test build**. It isn't signed by Apple, so macOS needs one extra step to allow it
(step 3 below). Thanks for trying it. Feedback is very welcome.

## What you need

- A Mac with macOS 11 or later (Intel or Apple silicon).
- **Reaper** (recommended). Orbit needs a host that can route many channels per track and a
  multichannel sidechain. Reaper handles every order. Most other hosts can't.
- Ambisonic material in **AmbiX** format (ACN channel order, SN3D normalisation), for example from
  the IEM or SPARTA plugins, and an ambisonic decoder to listen with (e.g. IEM BinauralDecoder).

## Install

1. Unzip the download.
2. Copy the plugins into your plugin folders (in Finder, press Cmd+Shift+G and paste the folder path):
   - `Orbit HOA.vst3` → `~/Library/Audio/Plug-Ins/VST3/`
   - `Orbit HOA.component` → `~/Library/Audio/Plug-Ins/Components/` (the AU version, optional)
3. **Allow the unsigned plugins:** open Terminal (Applications → Utilities) and paste this line, then press Return:

   ```
   xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/"Orbit HOA.vst3" ~/Library/Audio/Plug-Ins/Components/"Orbit HOA.component"
   ```

   This removes the "downloaded from the internet" flag, which would otherwise make macOS say the
   plugin "is damaged" or "can't be opened". It doesn't change anything else. If you skipped the AU,
   you'll see a harmless "No such file" message for it.
4. In Reaper: Options → Preferences → Plug-ins → VST → **Re-scan**. Orbit HOA appears under the
   manufacturer **summerk**.

## Set up in Reaper

Orbit sits on one track that carries **both scenes**: the main scene in the first half of the
track's channels, and the sidechain in the second half.

| Order | Channels per scene | Orbit track channels | Main scene on | Sidechain on |
|---|---|---|---|---|
| 1st | 4 | 8 | 1–4 | 5–8 |
| 2nd | 9 | 18 | 1–9 | 10–18 |
| 3rd | 16 | 32 | 1–16 | 17–32 |
| 4th | 25 | 50 | 1–25 | 26–50 |
| 5th | 36 | 72 | 1–36 | 37–72 |
| 6th | 49 | 98 | 1–49 | 50–98 |
| 7th | 64 | 128 | 1–64 | 65–128 |

1. **Orbit track:** set its channel count (the track's Route button → "Track channels") to the number
   in the table, and put Orbit HOA on it. Put the main scene here, either as items on this track or as a
   send into channels 1–N.
2. **Sidechain:** on the sidechain's own track (e.g. an encoded kick), make a send to the Orbit track
   and, in the send's channel settings, map its channels **1–N onto the second half** (for 7th order:
   1–64 → 65–128; for 1st order: 1–4 → 5–8).
3. **Output:** Orbit outputs the rotated main scene on channels 1–N. Put your decoder after Orbit
   (on the same track, or on a bus/master with at least N channels).

Use the same order for both scenes.

## The controls in brief

- **Threshold / Range:** the sidechain level where steering starts, and how many dB above it until
  full steering. The meter above the sphere shows the sidechain level.
- **Depth:** how far the scene moves at full steering.
- **Gain Atk / Rel:** how fast steering reacts as the sidechain gets louder and quieter.
- **Hold:** keeps the scene fully turned for a while after each hit (e.g. while the kick rings out),
  then lets it swing back.
- **Angle Atk / Rel:** how fast the scene swings out and back.
- **Tempo Sync:** sets Angle Rel and Hold in note values (1/16 to 4 bars) of the project tempo.
- **Max Az / Max El:** limits on turning (left/right) and tilting (up/down).
- **Direction:** Push (away from the sidechain) or Pull (toward it).
- **Virtual Points:** how many directions Orbit listens in. More = more precise but more CPU.
  64 is plenty up to 4th order; use about 72 at 5th, 100 at 6th, 128 at 7th.
- **Detect:** *Average* follows the overall direction of the sound (smooth); *Loudest* follows the
  strongest source (2nd order and up, more CPU).
- **The sphere:** orange = sidechain, ring = main scene before Orbit, cyan = after, yellow = target.
  Drag to rotate the view, double-click to reset.

## Known limits

- At high orders, *Loudest* with many virtual points is CPU-heavy (about 40% of a core at 7th order
  with 128 points). *Average* is much lighter.
- If the main scene is very diffuse (no clear direction), the steering can wander.
- Tested in Reaper on macOS. Other hosts haven't been tested yet.
- This is a test build: settings saved in your sessions may not load in a later release.

## Uninstall

Delete `Orbit HOA.vst3` and `Orbit HOA.component` from the folders in step 2.
