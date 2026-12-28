# Auto Envelope (shelved, 2026-12-27)

An attempt to set Gain/Angle attack and release automatically from the material.
Built, tested, tried in Reaper, and removed because it didn't sound right. Full code:
commit `d58c27c` (last version) on `main`; the first version is `17a3a71`.
`git show d58c27c:OrbitHOA/Source/OrbitTiming.h` (the folder was still called `OrbitHOA/` then) has the analyser.

## What it did

- **Analysis** (`OrbitTiming.h`, real-time safe): on the omni W of the sidechain, an onset
  detector on a 2 ms level (a hit = +6 dB over the recent floor or the dip since the last
  peak; only hits that reach the threshold count). Per hit: rise time, full decay (to −40 dB
  or back at the pre-hit level, or until the next hit), gap since the previous hit; medians
  over the last 12 hits. On the main scene: "sustain" = share of time within 10 dB of its
  recent peak.
- **Mapping** (last version): Gain Atk = rise / 2.3; Angle Atk = Gain Atk × (2 + 6·sustain);
  if there's room to swing back before the next hit, Hold = decay and the return is timed to
  finish before the next hit (Angle Rel = (gap − decay) / 3 × (0.6 + 0.4·sustain)); otherwise
  stay out until the next hit.
- **Learn** button: listen (8 hits or 10 s of audio), set the sliders, keep what it heard as a
  reference. **Auto** toggle: effective time = slider × (suggestion now / suggestion for the
  reference), limited to ¼–4×, without writing the parameters.

## Why it didn't work

- **Angle release always came out far too short** (e.g. 91 ms where 350 ms sounds natural).
  The rules tied it to the kick: first to its decay, then to "be back before the next hit",
  which at normal tempos forces a fast return. The release is an EMA time constant, so the
  move takes ~3× that: a 180° swoop in ~270 ms.
- **The sidechain's envelope is the wrong guide for angle timing.** It's reasonable for gain
  timing (how fast steering reacts to a hit), but how fast a whole scene can rotate without
  sounding abrupt depends on how far it moves and what the main scene contains.
- **Auto's scaling was hard to read:** it multiplied the slider values by a factor you couldn't
  see on the sliders, and reacted over ~6 hits + a 1 s glide, so it seemed not to respond.
- **Before Hold existed, nothing "waited for the decay":** steering follows the sidechain's
  level, so the return starts as soon as the level drops below threshold + range. That led to
  the Hold stage, which was kept as a manual control.

## If it comes back

- Tie angle timing to **musical time** (beats/bars from the DAW, or the gap between hits),
  not to the sidechain's decay. That's what replaced it: Tempo Sync for Angle Rel and Hold.
- Think of angle motion as a **speed** (degrees per second, maybe scaled by how far the scene
  moves), not as a copy of the trigger's envelope.
- Gain attack from the sidechain's rise time was the part that made sense.
- Show what any automatic mode is doing **on the controls themselves**, not in a status line.
