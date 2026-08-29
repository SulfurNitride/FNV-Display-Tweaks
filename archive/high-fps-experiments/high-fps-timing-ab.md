# High-FPS timer and Present A/B

Date: 2026-08-27

## Current status correction

This document preserves the controlled duplicate-timer-sample experiment and
its measured game-time result. It is not the current release architecture.
Later Present-only diagnostics found that the nominally steady 120/125 FPS
output still alternated many sub-2ms and 12-25ms Present intervals. The user
also observed jagged frametime directly. Therefore the earlier wording that the
overall 120+ FPS behavior was complete is withdrawn.

Current work uses an upstream-style NVTF binary as the sole simulation/timer
owner and a separate FNV Display Tweaks plugin for window and
presentation work.
The companion does not enable `bFixDuplicateTimerUpdates` and does not touch
FaceGen. See
[`implementation-and-timing-history.md`](implementation-and-timing-history.md).

## Scope

This investigation targeted the observed movement/animation speed-up and
stutter at 120 FPS and above. It deliberately did not modify or gate FaceGen.
Each accepted A/B changed one timing variable, and the timer-versus-Present
diagnostics were implemented before the simulation correction.

The measured A/B DLL was `build/NVTF.dll`, SHA-256
`1ac4bba2566bc73f8e807b59cb2315aa79824c827d763d31778fc212f05586bd`.
The final reviewed build removes two unused diagnostic-only globals and has
SHA-256
`9fbe83dcb83f7b35bf57a0b76e7dc0a3f7ea07e33a0254e3e0abde3fd3ce9960`;
the timing implementation is otherwise identical.
The runtime fixture was Fallout New Vegas 1.4.0.525 under the Fluorine Proton
prefix. MangoHud supplied the external frame cap.

## Facial speech baseline

Facial speech animation was positively observed before changing simulation
timing in a restored-upstream-timer build. Twelve consecutive close-up frames
showed mouth and jaw pose changes during speech. The retained DLL for that run
has SHA-256
`a1a06c2edfa325e1cb36c15499f8fa2b63acae8445e8d4fbc723eebebb2bc107`:

`runtime/private/startup-smoke-20260827T040339Z-1236033/`

The private evidence montage is retained at:

`runtime/private/evidence/restored-upstream-facial-speech-montage.png`

Later static-face observations reproduced at both 120 and 60 FPS, including
with the known-good DLL. They did not track frame rate or this timer change.
Automation had entered a different new-game/input state instead of replaying
the same dialogue save: the fixture had controller mode enabled, so injected
keyboard gameplay input was ignored. The original fixture configuration was
restored byte-for-byte after diagnosing that mismatch. This is recorded as a
test-harness limitation, not as a reason to add a FaceGen hook.

## Facial-duration follow-up

On 2026-08-28 the user reported a different and more specific failure in the
full modlist: the face animates while dialogue begins, finishes early, and then
remains still while the voice continues. This is the documented vanilla
high-framerate symptom, not evidence that Havok itself is advancing too fast.
The maintained GECK Engine Bugs page states that FNV lip sync is connected to
frame rate and runs too quickly above 60 FPS, and attributes its correction to
NVTF:

<https://geckwiki.com/index.php?title=Engine_Bugs_%28Fallout_New_Vegas%29>

The installed full-modlist NVTF is version 10.61.0.0. Its DLL has SHA-256
`b642ef95ff76fbc5265cf413a647d8017a617c5914a8f5697047a6320b54c45e`;
the accompanying PDB has SHA-256
`e40450938a64de5a0640ad0f05b3b574cea2d15de2efde3074eba5e8daa0f9ea`.
Those symbols match the current public timer implementation: they include
`TickFix::BSTimerSafe::TimeGlobalHook` and the Havok `fMaxTime` controls, but
no dedicated FaceGen, phoneme, lip-sync, or dialogue-timing function.

Targeted disassembly of the decrypted 1.4.0.525 image establishes a narrower
native call chain:

- `BSFaceGenAnimationData::Update` is at `0x0064B630` and receives one float
  argument.
- `0x0064B652-0x0064B655` copies that argument without scaling it.
- The modifier evaluator and the phoneme evaluator at `0x0064BA64` receive
  that same float.
- The evaluator at `0x0064CA60` reads the current keyframe time, adds the
  supplied float, and writes the new time.

Therefore an early-ending face can be caused by an oversized caller-supplied
delta or by more update calls than the audio interval warrants. The function
does not read Havok `fMaxTime` directly. Earlier diagnostics also observed
about 62-63 unique `TimeGlobal` updates/s while rendering 120 Presents/s. A
facial consumer reusing each timer delta on every render would explain the
reported approximately frame-rate-proportional speed-up, but that caller and
call count are not yet proven. This remains a testable hypothesis, not a basis
for another FaceGen hook.

The next controlled discriminator changes only the display limiter target and
replays the same voiced line at 60 and 120 FPS. If the facial duration doubles
at 60 and aligns with the voice, the defect is render-counted facial timing. If
the face ends at the same audio timestamp, the line's `.lip`/voice assets or a
different clock are implicated. No simulation-timing change is justified
before that A/B.

## Diagnostics added first

Frame-timing diagnostics now measure the timer update and D3D9 `Present`
independently. Per-second records include:

- exact raw timer sums, rates, zero/negative counts, and interval bins;
- observer QPC cadence at the timer-hook entry;
- post-`BSTimer::Update` real/game delta sums and interval bins;
- zero-clamp, NVTF-floor, native-10-ms, and duplicate-zero-fix counts;
- Present call rate, interval sum/bins, and average blocking time;
- timer-to-Present ratio and relevant game state flags.

The Present vtable observer is installed only when frame-timing logging is
explicitly enabled. Normal timer hooks do not call diagnostics, so the
production timing path does not acquire a logging lock or write a log.

## Root cause

At an external 120 FPS cap, the upstream QPC clock accumulated wall time at
approximately 1.000 seconds per second and timer/Present stayed 1:1. It also
returned two to six exact zero deltas per second. Upstream NVTF left `fClamp`
zero for those samples. Fallout's native `BSTimer::Update` path then supplied a
10 ms minimum update, inventing roughly 3-6% game time despite a correct raw
clock. This explains global movement/animation speed drift without requiring a
presentation or FaceGen patch.

The correction is the opt-in `bFixDuplicateTimerUpdates` setting. Only when
the raw delta is exactly `0.0`, and only outside save/new-game loading guards,
it sets `fClamp` to `0.001` ms. Positive samples, timer sampling, the QPC clock,
Present, loading behavior, and FaceGen are unchanged. This is neither a rolling
clock nor a debt/averaging filter.

## Native-code verification after external research

An external deep-research report correctly found that the public NVTF source
only identifies and calls `BSTimer::Update` at `0x00AA4EE0`; that wrapper alone
does not prove what the native function does. The retained smoke-test artifacts
do contain the missing primary evidence, however. Each
`FalloutNV.memory.bin` is a loaded image of the standard 1.4.0.525 executable,
after SteamStub has decrypted the code section.

All 49 retained images have the same SHA-256,
`320e424dec57915ed263943b4e6d3ec3b2bded9d278cb97c4146f276052bd5ab`,
for the `0x15c`-byte region beginning at `0x00AA4EE0`. Disassembly proves the
following conditional native path:

- `0x00AA4F10` loads `BSTimer::fClamp` from `this+0x04` and compares it with
  zero.
- A positive clamp uses the accumulator/remainder path, stores
  `fClamp * 0.001` into `this+0x0C`, and bypasses the native wait.
- A zero clamp reaches `0x00AA4F92`, derives the integer timer delta, maps an
  exact duplicate timestamp to 1 ms, and caps very long deltas at 166 ms.
- `0x00AA4FC7` compares that derived delta with integer `10`.
- When it is below 10, `0x00AA4FCD` computes `10-delta`, and
  `0x00AA4FDC` calls the import at `0x00FDF104`. The executable import table
  identifies that entry as `Sleep`.
- `0x00AA4FE2` then sets the delta to integer `10`; the following instructions
  multiply it by the approximately `0.001` seconds-per-millisecond constant
  and store it in `this+0x0C`.

The exact supported statement is therefore: **when the timer is enabled,
`fClamp` is zero, and the derived native timer delta is below 10 ms,
FalloutNV.exe 1.4.0.525 sleeps for the remaining interval and supplies a 10 ms
delta.** It is not an unconditional 10 ms floor, and it is not evidence that
Present or every game subsystem universally runs at 100 Hz.

The on-disk fixture executable has SHA-256
`518c87f58a6c4d9826e9ef8fbb7f4213882fa70822675610d45aea2464502a57`.
Its `.text` bytes are SteamStub-protected and cannot be meaningfully
disassembled at these virtual addresses before loading. This is why an
on-disk `objdump` appeared random while the retained loaded images yielded the
stable function above.

The loaded call-site context also shows `ECX` being set to the `TimeGlobal`
singleton at `0x011F6394` immediately before the call at `0x0086F296`.
Every retained image was captured after a timer hook had replaced that call,
so these artifacts do not preserve the original five call bytes. The official
NVTF source and hook-move commit remain the evidence for the original target;
the native function body above independently establishes the timer behavior.

## Controlled 120 FPS A/B

The same DLL, external limiter, VSync state, game/menu state, and diagnostics
were used. Only `bFixDuplicateTimerUpdates` changed.

| Measurement | A: correction off | B: correction on |
|---|---:|---:|
| accepted one-second samples | 55 | 57 |
| raw clock rate, average | 1.000119 | 1.000077 |
| Present interval rate, average | 1.000045 | 0.999972 |
| game-time rate, average | 1.043794 | 1.000080 |
| game-time rate, range | 1.027217-1.060354 | 0.991784-1.008023 |
| exact raw zeros per second | 3-6 | 2-5 |
| native 10 ms minimums per second | 3-6 | 0 |
| corrected duplicate zeros per second | 0 | 2-5 |

A, correction disabled:

`runtime/private/startup-smoke-20260827T064136Z-1317200/`

B, correction enabled:

`runtime/private/startup-smoke-20260827T064300Z-1318296/`

The positive raw-delta distribution and Present cadence were not altered. The
changed counter accounts exactly for the native-minimum events removed.

## 125 FPS confirmation

With the correction enabled, VSync was temporarily disabled so MangoHud's
125 FPS limit controlled presentation. Fifty-four accepted samples measured:

- loop rate: approximately 125 FPS;
- raw clock rate: 0.996704-1.004698, average 0.999959;
- game-time rate: 0.996708-1.004703, average 0.999962;
- Present interval rate: 0.999546-1.000490, average 1.000005;
- timer/Present ratio: 1.000;
- three to five exact zeros corrected per second, with zero native minimums.

Run and private screenshot:

`runtime/private/startup-smoke-20260827T065130Z-1324007/`

`runtime/private/evidence/duplicate-zero-fix-125fps.png`

The screenshot shows the requested flat 125 FPS MangoHud frametime trace. Both
external Fallout INI files were restored and verified byte-for-byte against
their pre-test backups afterward.

## Final build verification

The final reviewed build used exactly four parallel compile jobs and produced
an Intel i386 PE32 DLL. Both bounded runtime stages passed with the duplicate
correction reported as enabled by the installed timer hook:

- post-post-load: `runtime/private/startup-smoke-20260827T065733Z-1327912/`;
- 30-frame main loop: `runtime/private/startup-smoke-20260827T065742Z-1328345/`.

The Visual Studio project and filters also list the new diagnostics and window
hook translation units, so native Windows builds do not silently omit them.

One preceding 125 attempt is explicitly rejected. It remained in a black intro
video, never reached NVSE load hooks, and Proton logged GStreamer/quartz media
failures. Its ~20 Hz diagnostics describe the stalled video path, not gameplay:

`runtime/private/startup-smoke-20260827T064435Z-1319454/`

## External source review

- [Original NVTF](https://github.com/carxt/New-Vegas-Tick-Fix) establishes the
  original QPC sampling point and positive-delta floor retained here.
- [SSE Display Tweaks](https://github.com/SlavicPotato/SSEDisplayTweaks) keeps
  presentation limiting and game timing as separate concerns. Its Skyrim
  runtime addresses and control patches are not portable to Fallout New Vegas;
  the address-level audit is in `display-tweaks-backport-audit.md`.
- [MangoHud](https://github.com/flightlessmango/MangoHud) supplied the external
  limiter and frametime graph for the controlled runs.
- [DXVK configuration](https://github.com/doitsujin/dxvk/blob/master/dxvk.conf)
  was reviewed as an alternative external limiter. Earlier limiter-placement
  A/B runs showed the same raw-zero mechanism, so no internal limiter was added.

## Rejected experiments

The rolling 32-frame clock, FaceGen update gate, phoneme hold, direct
render-sampled delta, and presentation burst-debt clock remain removed. Two
internal limiter placements also produced inferior visible cadence and remain
removed. None should be repeated without new evidence. Detailed failure notes
remain in `codex-session-handoff.md`.
