# Orbit

A JUCE audio plugin (VST3 / AU / Standalone, macOS) that uses one **AmbiX ambisonic scene (the
sidechain) to rotate another (the main scene)**, pushing it away from or pulling it toward wherever
the sidechain's sound comes from. Orders 1 to 7 (4 to 64 channels). Public repo:
github.com/skrinsky/orbit, AGPLv3, releases as unsigned zips (see README).

The original FOA-only plugin ("Orbit FOA", code `B1pt`) lives in `OrbitFOA/`. That folder is local only
and ignored by this repo: it has its own local git repo and its own CLAUDE.md. Keep it working, and
don't add it to this repo.

## Layout

```
Orbit/
├── Orbit.jucer          # build config, source of truth: edit it, then resave
├── Source/
│   ├── PluginProcessor.*  # DSP, parameters, state, Hold, Tempo Sync
│   ├── PluginEditor.*     # controls + layout, tooltips
│   ├── SphereVisualizer.* # 3D sphere view
│   ├── PedalSwitch.h      # Push/Pull toggle drawing
│   ├── OrbitMath.h        # Vec3, Mat3, steerVector, SH rotation (Ivanic-Ruedenberg) up to order 7
│   └── OrbitDetect.h      # virtual points, SceneDetector (Average / Loudest)
├── Tests/               # unit tests + PluginHarness (OrbitHarness, OrbitProcTest)
├── dist/                # release README + make_tester_zip.sh (zips go to dist/out/, ignored)
└── notes/               # shelved ideas (Auto Envelope)
HOA_PLAN.md              # design + measurements for the HOA version
```

## Identity (don't change)

- Plugin code `OrbH`, manufacturer code `SUMK` (Orbit FOA keeps `Manu`). Hosts find plugins by these
  codes, so changing either breaks saved sessions.
- Display name "Orbit", files `Orbit.vst3` / `Orbit.component`. The bundle ID is still
  `com.summerk.OrbitHOA` (internal, left as is).
- Parameter IDs are part of saved state, so never rename them.

## Building and testing

```sh
~/JUCE/Projucer.app/Contents/MacOS/Projucer --resave Orbit/Orbit.jucer
xcodebuild -project Orbit/Builds/MacOSX/Orbit.xcodeproj -scheme "Orbit - All" -configuration Release build
auval -v aufx OrbH SUMK
```

The build installs into `~/Library/Audio/Plug-Ins` (rm + ditto, so a running Reaper keeps the old copy
until the plugin is re-added). JUCE 8 is in `~/JUCE`.

Tests:
- `Tests/hoa_rotation_test.cpp` and `Tests/detect_test.cpp` are standalone. Build them with
  `clang++ -std=c++17 -O2 -I Source`.
- `Tests/PluginHarness` (CMake):
  - `OrbitHarness all` loads the installed VST3/AU and checks layouts, rotation against the IEM
    encoder, detection, and FOA equality with the installed Orbit FOA.
  - `OrbitProcTest` compiles the processor directly and checks Hold and Tempo Sync.
    `OrbitProcTest snapshot <dir>` renders the editor to PNGs, the way to check layout changes.

## Signal flow (`processBlock`)

- Buses: main in = main out (order N, (N+1)² channels), sidechain in (order 1–7). Ambisonic or
  discrete layouts are accepted. In Reaper the track carries both: main on 1..C, sidechain on C+1..2C.
- AmbiX (ACN/SN3D) in, internal axes x = left, y = front, z = up.
- Detection: each scene is decoded to virtual points (`pts`, 8–128).
  - *Average* (energy vector) always uses 1st-order beams.
  - *Loudest* (order ≥ 2) uses max-rE beams at full order, with a 2 dB switching lock and a
    sub-point quadratic fit.
- Envelope: sidechain W level (dB) against `threshDb` / `rangeDb` gives the steering amount. Then
  **Hold** (keeps the peak amount for `hold` ms, restarted by a new rise), then gain attack/release.
- Steering (`orbit::steerVector`): shortest great-circle rotation toward the sidechain direction
  (pull) or its opposite (push), scaled, limited by maxAz / maxEl, and smoothed with angle
  attack/release.
- Rotation:
  - 1st-order main: a per-sample 3×3 matrix, identical to Orbit FOA.
  - Higher orders: the SH rotation matrix per 32-sample block, blended linearly.
- **Tempo Sync** (`sync`): Angle Rel and Hold come from note values (`aRelNote`, `holdNote`) and the
  host tempo (120 BPM 4/4 if the host gives none). A synced Angle Rel is the note length / 3, so the
  scene is ~95% back in one note.

## Real-time rules

- No allocation on the audio thread. All buffers are fixed-size (`kMaxPoints` = 128,
  `kMaxOrder` = 7), and the UI talks to the audio thread through atomics.
- Non-ASCII UI text goes through `juce::CharPointer_UTF8`.

## Parameters

| ID | Range | Default |
|---|---|---|
| `threshDb` / `rangeDb` | −60–0 / 1–48 dB | −30 / 12 |
| `depth` | 0–1 | 1 |
| `gAtk` / `gRel` | 1–200 / 1–500 ms | 10 / 80 |
| `hold` | 0–2000 ms | 0 |
| `aAtk` / `aRel` | 1–500 / 5–1500 ms | 40 / 350 |
| `maxAz` / `maxEl` | 0–180° | 180 / 180 |
| `push` | bool | true |
| `pts` | 8–128 | 64 |
| `detect` | Average / Loudest | Average |
| `sync`, `aRelNote`, `holdNote` | bool; 1/16 … 4 bars; Off + same | off; 1/4; Off |

Parameters are raw `AudioParameter*` with a hand-built state XML. Adding one means updating:
- the constructor;
- both state functions;
- the editor header and constructor, including the tooltip;
- `resized()`.

Tooltips are one short line.

## Commits

- Use the GitHub noreply email (already set in the local git config).
- No Claude co-author trailer.
