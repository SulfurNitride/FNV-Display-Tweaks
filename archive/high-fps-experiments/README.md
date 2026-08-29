# Archived high-FPS experiments

This directory preserves the high-FPS limiter, movie-pacing, Present/timer
diagnostics, and validation evidence developed during the
2026-08 investigation.

None of this source is compiled into `FNVDisplayTweaks.dll`. The production
plugin deliberately leaves framerate limiting, VSync policy, simulation time,
Havok, animation, and lip sync to upstream NVTF, the game, and the graphics
stack. The archive exists so the measurements and rejected approaches are not
lost or accidentally repeated.

The archived sources are research snapshots, not a second installable plugin.
They are intentionally excluded from CMake and are not supported for gameplay.

Notable conclusions:

- A debt-free xNVSE main-loop ceiling could limit ordinary gameplay, but did
  not make every engine phase reach the target.
- MessageMenu's roughly 190 FPS state was CPU work in the generic visible-menu
  and tile path, not a removable one-byte limiter.
- JohnnyGuitar's 40 FPS loading option was real; increasing its deadline to
  240 removed that cap, while a 240-to-1000 A/B did not raise the remaining
  roughly 190-198 FPS light-loading phase.
- High-frequency synchronous diagnostic flushing perturbed isolated frames;
  disabling those diagnostics still left transition and menu workloads.
- FaceGen gates, rolling clocks, phoneme holds, burst debt, and direct
  render-sampled simulation deltas were rejected and must not be revived as
  production fixes without new evidence.
