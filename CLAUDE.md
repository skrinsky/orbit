# Spatial Sidechain

A JUCE audio plugin (VST3 / AU / Standalone, macOS) that uses the **first-order ambisonics (FOA) signal of one sound scene (the sidechain) to rotate another scene (the main input)**, pushing it away from or pulling it toward wherever the sidechain's energy is coming from. The UI title calls it "Orbit: Dynamic Spatial Sidechain".

Status: working MVP / prototype. There is no git repo yet.

## Layout

```
spatialSidechain/
└── NewProject/                     # Projucer project (folder name is left over from the template)
    ├── NewProject.jucer            # Source of truth for the build config. Edit it in Projucer, then re-save the exporters
    ├── Source/
    │   ├── PluginProcessor.h/.cpp  # all the DSP, parameters, state
    │   └── PluginEditor.h/.cpp     # simple slider UI and debug readout
    └── Builds/MacOSX/
        ├── Spatial Sidechain.xcodeproj   # current Xcode project
        ├── NewProject.xcodeproj          # older one from before the rename (probably stale)
        └── build/                        # Xcode build output
```

- **JUCE**: 8.0.3 (Projucer), modules found through the global path `~/JUCE/modules` (`../../JUCE/modules` in the .jucer).
- **Class names** are still the template defaults: `NewProjectAudioProcessor` and `NewProjectAudioProcessorEditor`.
- **Names in use**: the product is "Spatial Sidechain", `getName()` returns `"DynamicSpatialSidechainFOA"`, the UI header says "Orbit", the Xcode target is `NewProject`, and the bundle ID is `com.summerk.SpatialSidechain`.

## Building

1. Open `NewProject/NewProject.jucer` in Projucer, then save it to regenerate `Builds/MacOSX/Spatial Sidechain.xcodeproj`.
2. Build in Xcode, or from the command line:
   `xcodebuild -project "NewProject/Builds/MacOSX/Spatial Sidechain.xcodeproj" -configuration Debug`

## Signal flow (`processBlock`)

Buses: **Main In (FOA, 4ch)**, **Sidechain In (FOA, 4ch)** and **Main Out (FOA, 4ch)**. `isBusesLayoutSupported` accepts only FOA on all three buses. If any bus doesn't have 4 channels, the plugin passes main in straight to main out.

For every sample:
1. **Read in AmbiX order** (W, Y, Z, X) and remap to the internal axes: X = left/right, Y = front/back, Z = up/down.
2. **Decode both scenes to N virtual points** (`pts`, 8–128). With 8 points it uses a fixed cube at ±35° elevation; with more it uses a Fibonacci sphere. Decoding is `W·√½ + X·vx + Y·vy + Z·vz`.
3. **Track per-point RMS** with a smoothing filter (time constant `rmsTauSec` = 20 ms).
4. **Energy vectors**: each scene's RMS-weighted average of the point directions. The direction gives where the energy is coming from, and the length gives how focused it is.
5. **Envelope**: `Erel = (ΣRMS_side / ΣRMS_main) · drive`, squashed with `E/(E+1)` into 0..1, then compressed by threshold/ratio and smoothed with gain attack/release. `scale = depth · env`.
6. **Steering**: the target is the sidechain direction (pull) or its opposite (push). The plugin finds the az/el difference from the main scene's direction to the target, multiplies it by `scale`, limits it to ±maxAz/±maxEl, and smooths it with angle attack/release.
7. **Rotate the main scene**: yaw about Z, then a tilt about the internal X axis. W passes through unchanged. Output is written back in AmbiX order.
8. At the end of each block, the values from the last sample go into atomics for the editor's debug readout (`getDebugState`).

## Parameters

| ID | Name | Range | Default |
|---|---|---|---|
| `thresh` | Threshold | 0–1 | 0.90 |
| `ratio` | Ratio | 1–20 | 2 |
| `depth` | Depth | 0–1 | 1.0 |
| `drive` | Drive (dB) | −12–+24 | 0 |
| `gAtk` / `gRel` | Gain attack / release (ms) | 0.5–200 / 1–500 | 10 / 80 |
| `aAtk` / `aRel` | Angle attack / release (ms) | 1–500 / 5–1500 | 40 / 350 |
| `maxAz` / `maxEl` | Max rotation (deg) | 0–180 / 0–90 | 180 / 90 |
| `push` | Push (away) vs pull | bool | true |
| `pts` | Virtual points | 8–128 (int) | 64 |

Parameters are raw `AudioParameter*` pointers added with `addParameter` (the plan is to move to APVTS later). Plugin state is saved and loaded as a hand-built ValueTree/XML (`makeStateXml` / `applyStateTree`). **Adding a parameter means updating the constructor, both state functions, the editor header, the editor constructor, and `resized()`.** `savePresetToFile` / `loadPresetFromFile` exist, but nothing in the UI calls them yet.

## Known issues / things to check

- **Elevation steering is approximate.** The "el" rotation tilts the scene about the left/right axis, so it only lines up with true elevation when the target is roughly in front or behind. For off-axis targets, yaw and tilt get mixed together.
- **Yaw sign convention**: `azFrom` measures clockwise (`atan2(-x, y)`), but the rotation matrix uses `cy·X − sy·Y`. It's worth confirming by ear or with a test signal that "pull" really turns toward the sidechain.
- **W scaling**: decoding uses `W·√½`, which is a FuMa-style weighting. Under AmbiX/SN3D, W isn't pre-scaled, so the virtual-point directivity may be slightly off.
- **Audio-thread allocation**: changing `pts` calls `updateVirtualLayout()` inside `processBlock`, and that reallocates vectors.
- **CPU**: every sample does 2×N decodes, N square roots and several trig calls. That's fine at 64 points, but heavy at 128 and high sample rates. Also, `driveDb->get()` is read on every sample.
- **UI layout**: the push toggle sits in the bottom 36px of the right column, which overlaps the space for the debug readout. The labels are set to ignore mouse clicks to work around this.
- **Hosts**: the sidechain bus is a 4-channel FOA input. In some DAWs (e.g. Reaper) you have to route 8 channels into the track, with channels 5–8 as the sidechain.
- `NewProject.xcodeproj` is probably stale and could be deleted.

## Ideas / next steps

- Move to `AudioProcessorValueTreeState`; this would also make state saving much simpler.
- Do the rotation as a true quaternion/axis-angle turn from the main direction to the target, instead of separate az/el deltas.
- Rename the classes and folder away from `NewProject`, and pick one product name.
- Add a visualizer showing the side and main energy directions on a sphere or circle.
- Run `git init` and add a `.gitignore` covering `Builds/**/build`, `xcuserdata` and `.DS_Store`.
