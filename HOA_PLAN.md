# Plan: Higher-Order Ambisonics (HOA) in Orbit

Goal: Orbit accepts AmbiX (ACN / SN3D) input from 1st up to 7th order for both the main scene and the sidechain. It rotates the main scene correctly at its full order and can use the extra orders to find directions more precisely.

Status (2026-12-27): Phases 0–3 done in `OrbitHOA/`, except the by-ear check (3.3). The Reaper check (1.5) passed: Reaper 7.30 gives Orbit HOA 64 + 64 channels at 7th order, and it sounds right. Tests: `OrbitHOA/Tests/hoa_rotation_test.cpp` (maths) and `OrbitHOA/Tests/PluginHarness` (loads the built plugins: layouts, rotation vs the IEM StereoEncoder at orders 2–7, FOA bit-exact vs the old Orbit). Phase 4 done (see its "Result" note). Phase 5 (CPU) is next.

**This is a new, separate plugin.** The existing FOA-only Orbit (`Orbit/`, plugin code `B1pt`) stays exactly as it is and keeps working until the new one is confirmed. The new plugin handles both FOA and HOA.

---

## Decisions (proposed defaults)

| Question | Proposal | Why |
|---|---|---|
| Max order | **7** (64 channels) | Reaper 7.30 allows 128 channels per track, so 7th-order main + 7th-order sidechain fits exactly. |
| Sidechain order | **Independent of the main scene**, 1st to 7th | Lets you steer a 7th-order scene with a 1st-order sidechain, and the other way round. |
| Normalisation | **AmbiX only** (ACN order, SN3D) | Matches ambix / IEM tools. N3D or FuMa would need a converter in front of Orbit. |
| Detector | **Two modes: Average (current) and Loudest** | Averaging is smooth but vague with several sources. Following the loudest source uses the HOA precision. |
| Build order | Rotation first, detection second | HOA rotation is useful on its own and can be checked against real encoders before detection changes. |

---

## Phase 0: Separate project (small)

1. Copy `Orbit/` to `OrbitHOA/`. Don't change anything in `Orbit/`.
2. In `OrbitHOA/OrbitHOA.jucer`: name **Orbit HOA**, a new project id, an explicit plugin code **`OrbH`** (the old one is `B1pt`, derived from the old project id), and bundle ID `com.summerk.OrbitHOA`. Same manufacturer code, so both show up under the same maker in hosts.
3. Build it and confirm that both plugins install side by side (`Orbit` and `Orbit HOA` in `~/Library/Audio/Plug-Ins/{Components,VST3}`), and that `auval -v aufx OrbH Manu` and `auval -v aufx B1pt Manu` both pass.

## Phase 1: Buses and channel layouts (small)

1. `isBusesLayoutSupported`: main in = main out = `ambisonic(N)` for N = 1 to 7. Sidechain = `ambisonic(M)` for M = 1 to 7, independent of N.
2. Read `mainOrder` / `sideOrder` from the current layout in `prepareToPlay`. Store them and the channel counts `(N+1)²`.
3. Keep the existing passthrough fallback for anything unexpected.
4. **Default layout:** a fresh instance defaults to FOA on all buses, so in a host that doesn't negotiate layouts it behaves like the old Orbit. (Old sessions aren't affected: they use the old plugin, which isn't changed.)
   - **Reaper routing that works (7th order):** the Orbit HOA track has 128 channels; plugin pins 1–64 = main, 65–128 = sidechain (Reaper's automatic mapping). Route the 64-channel sidechain source onto track channels 65–128 (e.g. map the kick's 1–64 onto 65–128). The master needs 64 channels if the decoder sits on the master.
5. **Check early:** that a 64 + 64 channel VST3 bus actually instantiates in Reaper 7 (JUCE + VST3 speaker arrangements up to 7th order). Also check which orders the AU accepts; Logic is limited here.

## Phase 2: HOA rotation (the hard part, medium)

At 1st order, rotation is the 3×3 matrix we already have. At order *l*, the *2l+1* channels of that order mix among themselves through a *(2l+1)×(2l+1)* matrix derived from the same 3×3 rotation.

1. **Matrices:** implement the real spherical-harmonic rotation recursion (Ivanic & Ruedenberg 1996, with the 1998 correction). It builds the order-*l* matrix from the order-1 and order-(l−1) matrices.
   - Put it in `OrbitMath.h` (header-only, JUCE-free) so it can be unit-tested.
   - Use fixed storage for up to order 7 (block sizes 1, 3, 5 … 15), so there are no allocations.
2. **Axes:** Orbit's internal axes (x = left, y = front, z = up) map onto the AmbiX order-1 channels as Y = left, Z = up, X = front. The recursion needs the rotation expressed in that SH basis. Get this mapping right once, in one place.
3. **Update rate:** compute the matrices every 32 samples (not once per block, whose length the host decides). Crossfade linearly per sample between the previous and new matrices to avoid zipper noise. Steering is already smoothed, so this is inaudible.
   - A linear blend of two rotation matrices isn't exactly a rotation, which causes a slight level dip partway through. With 32-sample steps of an already-smoothed rotation the error is tiny, but Phase 3 measures it (see 3.1).
   - **A 1st-order main scene keeps today's per-sample path** (Rodrigues 3×3 every sample), so current FOA behaviour stays exactly the same. When the main scene is 2nd order or higher, every order (1st included) uses the crossfaded matrices, so all orders rotate together.
4. **Cost:** applying the matrices is Σ(2l+1)² multiply-adds per sample for l = 0…N: 84 at 3rd order, 680 at 7th. That's negligible. Recomputing the matrices every 32 samples is also cheap.
5. **Normalisation:** SN3D vs N3D only scales whole orders, so it doesn't affect the rotation.

## Phase 3: Verify the rotation (small–medium; do before moving on)

1. **Unit test (pure maths):** encode random directions analytically up to 7th order (SN3D) and rotate them with random rotations. The result must equal the encoding of the rotated direction, with error under about 1e-4. Also check that each block stays orthogonal (R·Rᵀ = I).
   - Crossfade test: run a fast full-steer sweep and measure the worst energy deviation of a rotated plane wave between matrix updates. It should be well under 0.1 dB; if it isn't, shorten the update interval.
   - FOA regression: at 1st order, Orbit HOA's output must match the old Orbit plugin sample for sample (same input, same parameters). Both are installed, so the test host can load them side by side.
2. **Against real encoders:** use the existing VST2 test host with `ambix_encoder_i2_o3` (also o5 / o7 if installed). Encode at direction *d*, rotate with Orbit, and compare channel by channel against the encoder at the rotated direction.
3. **By ear:** in Reaper with an ambix or IEM binaural decoder, check push, pull, poles and diagonal moves at 3rd order.
4. Move the test harnesses from the scratchpad into the repo (`Tests/`) so they can be re-run.

## Phase 4: HOA direction detection (medium–large)

1. **Decoder:** precompute a decode matrix [virtual points × channels] for the actual order, with per-order **max-rE weights** to keep side lobes low. Rebuild it when `pts` or the order changes, into fixed storage (128 × 64) so it stays real-time safe.
2. **Detector modes:**
   - **Average** (current): the energy-weighted mean direction. Smooth, but with two sources it points between them.
   - **Loudest:** the strongest virtual point, refined between neighbouring points for sub-point precision. Add hysteresis so that two equally loud sources don't make it flip back and forth.
3. **Virtual Points guidance:** narrower beams need denser points. As a rule of thumb, pts ≥ 2·(N+1)²: about 32 at 3rd order, 72 at 5th and 128 at 7th. Consider raising the `pts` maximum to 256.
4. The sidechain level (threshold detector) stays on the omni W channel; no change there.

**Result (implemented in `OrbitDetect.h`, measured in `Tests/detect_test.cpp` and the plugin harness):**
- **Average keeps the 1st-order beams at every order.** Measured, HOA beams made it *worse*: one source snapped towards the grid points (1.9° mean at 7th order / 64 pts vs 0.25°), and with two sources it landed further between them (25° vs 18° from the louder one). So Average behaves exactly like the FOA Orbit, and it stays cheap.
- **Loudest uses max-rE beams at the scene's full order (2nd+).** The peak is refined by fitting a quadratic to log-energy around it (a beam is close to Gaussian near its peak), which removes the grid bias: one source within 0.2–0.5° mean (1° at 7th order with 64 pts, so use 128 there). With a second source 6 dB down it finds the louder one within 0.2–0.4° at 3rd order and up (17° for Average); in the plugin, 0.5–0.7°.
- **Hysteresis:** switches source only when the other is more than 2 dB louder (tested: stays at +1 dB, switches at +4 dB), follows a moving source (90°/s within 1°).
- **At 1st order Loudest falls back to Average:** the beams are too wide to separate sources, and the lock jittered (186 jumps in 2 s with two equal sources).
- `pts` stays at max 128: that's the 2·(N+1)² guideline at 7th order.

**Accuracy vs CPU (2026-12-27, Release build, before Phase 5).** Same order on both scenes. CPU = % of one core at 48 kHz (`OrbitHarness cpu`). Error = mean degrees off: "1 src" = a single source, "2 src" = the louder of two sources 90° apart, the other 6 dB down (`detect_test`).

| Order | Pts | Avg CPU | Avg 1 src | Avg 2 src | Loudest CPU | Loudest 1 src | Loudest 2 src |
|---|---|---|---|---|---|---|---|
| 1 | 32 | 1.4% | 0.6° | 17° | (= Average) | | |
| 1 | 64 | 2.0% | 0.3° | 17° | (= Average) | | |
| 1 | 128 | 3.2% | 0.1° | 17° | (= Average) | | |
| 2 | 32 | 1.5% | 0.7° | 17° | 6.1% | 0.8° | 2.0° |
| 2 | 64 | 2.1% | 0.2° | 18° | 11.0% | 0.5° | 2.0° |
| 2 | 128 | 3.3% | 0.1° | 17° | 19.5% | 0.3° | 2.4° |
| 3 | 32 | 1.6% | 0.6° | 18° | 6.1% | 1.1° | 1.0° |
| 3 | 64 | 2.3% | 0.2° | 18° | 9.7% | 0.4° | 0.4° |
| 3 | 128 | 3.5% | 0.1° | 17° | 16.9% | 0.2° | 0.2° |
| 5 | 32 | 2.4% | 0.7° | 17° | 9.1% | 1.6° | 1.7° |
| 5 | 64 | 3.0% | 0.3° | 18° | 14.2% | 0.5° | 0.5° |
| 5 | 128 | 4.3% | 0.1° | 17° | 24.7% | 0.2° | 0.2° |
| 7 | 32 | 4.3% | 0.6° | 17° | 14.2% | 4.0° | 5.9° |
| 7 | 64 | 4.6% | 0.3° | 18° | 22.6% | 0.9° | 1.0° |
| 7 | 128 | 5.8% | 0.1° | 17° | 39.7% | 0.3° | 0.3° |

## Phase 5: CPU (medium)

Detection is the expensive part: 2 scenes × pts × (N+1)² multiply-adds per sample. At 7th order with 128 points that's about 16k per sample, which is too much done naively.

Mitigations, in order of payoff:
1. Run the analysis at a lower rate: the energies are already smoothed over 20 ms, so analysing every 4th–8th sample loses nothing.
2. Do block-wise matrix multiplies with SIMD (`juce::FloatVectorOperations` or Accelerate) instead of per-sample loops.
3. Option to use HOA detection on the sidechain only, keeping the main scene's direction at 1st order.

Target in the Release build: under 5% of a core at 3rd order and under 15% at 7th. Measure with the existing CPU harness.

## Phase 6: UI (small)

1. Show the detected order and channel count, e.g. "3rd order · 16 ch", near the title or visualizer.
2. Detector mode switch (Average / Loudest) with a tooltip.
3. Virtual Points tooltip: recommend a count for the current order, and maybe show a hint when it's too low.
4. Optional: an energy heat-map on the visualizer sphere, which would show the extra HOA resolution.

## Phase 7: Docs and cleanup (small)

- Update `CLAUDE.md`: the two plugins side by side, buses, rotation, detector modes, the verification results and the CPU numbers.
- Once Orbit HOA is confirmed in real sessions, decide whether to retire the old Orbit. Not before.
- Write down the AmbiX-only requirement in the plugin description and tooltips.

---

## Extra: Learn / Auto timing (added 2026-12-27, done)

Suggests Gain Atk/Rel and Angle Atk/Rel from the material (`OrbitTiming.h`, tested in `Tests/timing_test.cpp` and `OrbitHarness timing`).
- **Measured:** sidechain hits (onset = level jumps 6 dB above the recent floor, or above the dip since the last peak; only hits reaching the threshold count): rise time, decay time (−20 dB or down to the threshold), gap between hits. Main scene: sustain (share of time within 10 dB of its recent peak).
- **Decay** is the full decay: until −40 dB or back at the level before the hit (or the next hit).
- **Hold (ms)** parameter (0–2000, default 0 = no hold, exactly the old behaviour): the steering stays at its peak this long after the sidechain peaks, then releases. A clear new rise restarts it.
- **Mapping:** Gain Atk = rise / 2.3; Angle Atk = Gain Atk × (2 + 6·sustain). If there's room to swing back before the next hit (gap − decay ≥ 80 ms and ≥ ¼ gap): Hold = decay, Angle Rel = room / 3 × (0.6 + 0.4·sustain), Gain Rel = Angle Rel / 2. Otherwise (fast tempo, long decays) it stays out until the next hit: Hold = 1.25 × gap, Gain Rel = decay / 2.3, Angle Rel = Gain Rel × (1.5 + 2.5·sustain).
- **Learn** finishes by itself after 8 hits or 10 s of audio (counted in audio, so it can be started before pressing play; 60 s wall-clock safety net).
- UI: an **Auto Envelope** section (on/off, Learn, status line). Learn only works while Auto Envelope is on; switching it off cancels a Learn in progress. Off = the sliders exactly as set.
- **Learn** (button, not a parameter): listen, then set the four sliders and keep what it heard as the reference (saved with the session).
- **Auto Envelope** (parameter `autoTime`, first called Auto Timing): effective time = slider × (suggestion now / suggestion for the reference), limited to 1/4–4×, gliding over about 1 s. It never writes the parameters. Without Learn, the first 4 hits become the reference. Off = exactly the sliders (FOA output unchanged).
- Examples (Gain Atk / Gain Rel / Hold / Angle Atk / Angle Rel): kick every 500 ms over a pad → 3 / 45 / 227 / 25 / 91 ms (out for the decay, back before the next kick); hi-hat 16ths → 2 / 31 / 156 / 15 / 123 ms (stays out); short kick every second → 2 / 155 / 71 / 18 / 310 ms.
- Processor tests (`OrbitProcTest`): Auto on/off/on, a slider moved while off, Learn finishing by itself, Hold keeping the steering out for the decay.

## Risks / open questions

- **Host limits:** 64 + 64 channel buses in VST3/Reaper (Phase 1 check), and AU HOA support.
- **Loudest-mode jumping** between similar sources: how much hysteresis feels right is a listening question.
- **Channel-order mistakes** are the most likely bugs. Phase 3 is designed to catch them before anything else is built on top.
- **CPU at 7th order:** Phase 5 may need the reduced analysis rate as the default, not an option.

## Suggested order of work

0 → 1 → 2 → 3 (usable HOA rotation, verified) → 4 → 5 → 6 → 7
