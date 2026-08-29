# Framerate limiter and frametime validation

Date: 2026-08-28

## Scope

The archived FNV Display Tweaks experiment provided `FramerateLimit` in `[Render]`.
`0` disables the limiter; positive values are accepted through 240 and larger
values are clamped to 240. The shipped configuration uses 240 as a safety
ceiling.

This is not an NVTF replacement. The limiter does not patch `BSTimer`, Havok,
FaceGen, lip sync, movement, or animation. Official xNVSE revision
`e9d404b981a4d1f5d04c9594f288ecb1bbb803f6` dispatches
`kMessage_MainGameLoop` at its foreground main-loop hook before its per-loop
plugin/event work. The limiter waits at that message and sets its next reference
to the completed wait time. A late frame is therefore resynchronized; missed
time is never carried into a short catch-up frame.

This placement is intentionally different from the removed pre-/post-Present
experiments. The D3D9 diagnostics established one Present per completed xNVSE
loop and one stable caller, `FalloutNV.exe+00A7CCE3`, before the limiter was
implemented.

Primary references:

- xNVSE main-loop dispatch:
  <https://github.com/xNVSE/NVSE/blob/e9d404b981a4d1f5d04c9594f288ecb1bbb803f6/nvse/nvse/Hooks_Gameplay.cpp#L888-L944>
- SSE Display Tweaks limiter and before/after-Present configuration used as a
  design comparison:
  <https://github.com/SlavicPotato/SSEDisplayTweaks/blob/master/SSETweaks/Render/FramerateLimiter.h>
- Official NVTF, retained as the sole simulation-timing owner:
  <https://github.com/carxt/New-Vegas-Tick-Fix>

## Diagnostics

Opt-in timing logs now report:

- Present frequency and interval average/minimum/maximum/standard deviation;
- time blocked inside Present and work outside Present, each with standard
  deviation;
- Present count per xNVSE loop and stable caller module/offset;
- unique Fallout timer update frequency, accumulated real/game rate, and clamp;
- limiter loop interval average/minimum/maximum/standard deviation, wait count,
  overrun count, wait duration, and missed-deadline lateness.
- visible FNV menu transitions and the active menu label on limiter samples.

The fourth value in each `interval-ms`, `block-ms`, and `work-ms` tuple is the
standard deviation. Diagnostics are read-only except for the explicitly enabled
limiter wait.

## Full-modlist controls

Every run below used:

- `$HOME/Desktop/FNV-Modded-New-Vegas.sh`;
- the Fluorine prefix at `$HOME/.local/share/fluorine/Prefix/`;
- the `Viva New Vegas Extended` profile with 148 mods and 44 plugins;
- `NVTF` and `NVTF - INI` enabled;
- the same 1920x1080 internal resolution and 3840x2160 borderless output;
- the same DLL and `PresentInterval=0` for the target sweep;
- no plugin FPS OSD and no external FPS cap;
- a bounded automatic exit after a target-proportional loop count.

Only `FNVDT_FRAMERATE_LIMIT` changed between target-sweep runs. The monitor has
no mode above 120 Hz, so values above 120 validate loop/timer behavior and the
configured ceiling, not 240 distinct visible refreshes.

| Limit | Concrete steady behavior | Retained log |
|---:|---|---|
| 0 | A menu phase reached 1,074.35 loops/s and Fallout game time reached 3.97508 seconds per wall second; the heavier scene then settled at 188-191 FPS. Uncapped is supported but not a safe default. | `runtime/private/main-loop-limiter-ab-20260828/internal-0-stddev.log` |
| 120 | Normal windows held 120.00 loops/s; limiter-boundary deviation was as low as 0.004-0.006 ms and Present deviation was normally about 0.62-1.32 ms. One 40.55 ms upstream stall was recorded identically by loop and Present diagnostics. | `runtime/private/main-loop-limiter-ab-20260828/internal-120-stddev.log` |
| 144 | Held about 143.2-144.0 FPS; limiter deviation was normally 0.00-0.41 ms and Present deviation 0.55-0.87 ms, with zero to three overruns/s. | `runtime/private/main-loop-limiter-ab-20260828/internal-144-stddev.log` |
| 165 | The heavier scene settled around 163.4-163.7 FPS; limiter deviation was about 0.46-0.50 ms and Present deviation 0.72-0.81 ms. | `runtime/private/main-loop-limiter-ab-20260828/internal-165-stddev.log` |
| 180 | Initially reached 179.6-179.7, then became workload-bound around 175.6-178.5 with 1.0-1.7 ms Present deviation and occasional 18-26 ms stalls. | `runtime/private/main-loop-limiter-ab-20260828/internal-180-stddev.log` |
| 240 | Initially reached 238.9-239.2. The heavier scene became workload-bound around 188-191 FPS; typical steady Present deviation was 1.25-1.52 ms and 155-169 loops/s missed the 4.167 ms target. No catch-up burst was issued. | `runtime/private/main-loop-limiter-ab-20260828/internal-240-stddev.log` |

The 120-versus-240 external-limiter control is retained separately under
`runtime/private/present-cap-ab-20260828/`. It independently reproduced the
same approximate 190-195 FPS workload ceiling at a requested 240 cap.

## Normal deployed state

The development mod is left with `PresentInterval=-1` and
`FramerateLimit=240`. FalloutPrefs requests interval-one VSync on the 120 Hz
display. The final bounded full-modlist run held 120.00 FPS, normally showed
about 1.0-1.2 ms Present deviation, kept Fallout's timer around 1.013x real time,
and recorded one 26.14 ms stall. The remaining ~1.3 percent timer offset matches
the enabled upstream NVTF `bSpiderHandsFix=1`; this plugin does not override it.

Retained log:
`runtime/private/main-loop-limiter-ab-20260828/deployed-default-240-vsync.log`
(SHA-256 `3c145160bb1feeaad93b3f1d8980f79cf633b3c5f1a11dada5f9b64890860315`).

## Main-menu frametime follow-up

The user's full-modlist menu trace showed normal high-FPS gameplay but isolated
18-50 ms pre-Present hitches and a visibly jagged menu graph. One loading/menu
transition issued 22 Presents in one loop and exposed a second caller,
`FalloutNV.exe+00AC13F6`; that transition topology is not representative of
steady gameplay.

Single-variable controls ruled out the obvious companion causes:

- NVR disabled versus enabled retained matching approximately 25.8 ms menu
  outliers.
- Disabling the internal limiter while VSync held 120 retained a 25.5 ms
  outlier.
- Changing only `fMainMenuBkgdUpdateInterval` from 10 to 3600 seconds retained
  22-44 ms hitches.
- VSync on versus off at an internal 120 limit retained matching 28-30 ms
  pre-Present work hitches.
- The audited base fixture with only upstream NVTF and Display Tweaks retained
  28-43 ms native/menu hitches, ruling out the full modlist as a necessary
  cause.

The retained controls are under
`runtime/private/menu-background-ab-20260828/`; the base-fixture run is
`runtime/private/display-tweaks-smoke-20260828T053800Z-1788846/`.
Limiting to the 120 Hz display refresh improves ordinary menu interval variance
relative to requesting 240 with VSync, but it does not remove the isolated
upstream stall. The limiter cannot repair work which completes before its wait
point.

## Utilities-checker popup and menu-state evidence

The 2026-08-28 visible full-modlist run added read-only menu-state labels before
changing any limiter policy. NVR, its Hikikomori configuration, and its SSIL
shader package were disabled in the profile; `/proc/<Fallout PID>/maps`
contained `FNVDisplayTweaks.dll` and upstream `NVTF.dll`, and no
`NewVegasReloaded.dll`.

FNV keeps `LoadingMenu`, `StartMenu`, and `HUDMainMenu` visible together during
the main menu. Opening ML Utilities Checker's `All utilities installed!` popup
added exactly the `MessageMenu` visibility bit. In that modal state:

- Present rate and main-loop rate both measured 190.91 Hz;
- time blocked inside Present averaged 0.005 ms;
- work before Present averaged 5.233 ms;
- the 240 Hz limiter waited on only 20 of 192 loops and found 172 loops already
  past the 4.167 ms deadline.

After the message bit cleared, the unchanged process returned to approximately
239-240 Hz. This proves the reported 191 FPS is a workload ceiling in the
message-box/UI path, not a hidden 190 FPS cap, VSync, Present blocking, or the
plugin limiter. Removing the limiter cannot make already-late frames complete
sooner.

A later full-modlist control removed all high-frequency DLL timing output and
captured presentation externally with MangoHud. The retained capture is
`runtime/private/mangohud-clean-ab-20260828/diagnostics-off.csv`. Ordinary
steady one-second windows delivered 239-241 frames with 4.166-4.170 ms average
frametime and typically 0.03-0.15 ms standard deviation. The remaining large
42-148 ms samples clustered around menu/load state transitions. This rules out
the earlier synchronous diagnostic output as the cause of the sustained
MessageMenu rate while confirming that it could contaminate isolated-spike
measurements. `WriteLine` no longer calls `FlushFileBuffers` for every line;
high-frequency diagnostics remain disabled in the normal modlist.

The general 240 ceiling applies at xNVSE's normal main-loop boundary, including
main menus and popups. A real game-load transition exposed a separate nested
loading render path. In the steady sample, 32 Presents occurred while no normal
main loop completed: 21 came from the main-thread loading caller
`FalloutNV.exe+00AC13F6`, and 11 came from the normal Present caller on a
secondary thread. Present rate was 31.31 Hz, time blocked inside Present averaged
0.006 ms, and time outside Present averaged 31.931 ms. The loading path therefore
bypasses the main-loop limiter and is workload-bound rather than VSync-bound.

Disassembly of the Steam 1.4.0.525 runtime explains the direct loading path. The
call chain is
`+00AC13F6/+00AC0F6E/+00AC2445/+001D16D9/+001E234B/+001E101F`.
The renderer at `0x00EC0E00` repeatedly calls the loading worker/renderer at
`0x00EC1060`; its optional interval is the loader object's float at offset
`+0x28`. Both observed constructors pass `0.0`, and zero explicitly skips the
elapsed-time threshold at `0x00EC0F75`. The loader is already presenting every
completed work iteration. Raising the normal-loop ceiling or suppressing a wait
cannot turn those approximately 31.9 ms work iterations into 4.2 ms iterations.
Cadence diagnostics now report that live field as
`loading-render-interval-s`. A subsequent visible modlist load reported
`0.000000` while running at 32.59 Hz with 30.676 ms average work outside
Present, confirming the static finding at runtime. The diagnostic uses guarded
process reads because the loader object can be destroyed at load completion.

JohnnyGuitar's separate loading-worker patch was also isolated. Runtime
function `0x0078D490` initializes its integer deadline interval to 50 ms at
`0x0078D4A4`; JohnnyGuitar writes `floor(1000 / iFPSLimitLoadScreen)` there.
Changing the configured value from 40 to 240 removed the real 25 ms/40 FPS
limit. A subsequent one-variable control changed 240 to 1000, reducing that
deadline from 4 ms to 1 ms, but the visible light loading phase remained about
190-198 FPS. The setting was restored to 240. The failed 1 ms control proves
that the residual rate is not this coarse worker deadline and avoids claiming
that another integer uncap can manufacture 4.167 ms completed load iterations.

A prior uncapped normal-loop control exceeded 1,000 loops/s in a menu phase and
accelerated the upstream game timer. SSE Display Tweaks separately limits its
loading state and recommends 60 FPS; its own INI says it found no evidence that
uncapping improves load time and warns that doing so can cause an infinite load
or crash. FNV's loading renderer is already uncapped in the reproduced path, so
no speculative loading-loop patch is justified.

## Interpretation and limitation

The limiter enforces a ceiling; it cannot guarantee the configured FPS when a
scene's real work exceeds the frame budget. Its debt-free policy deliberately
prefers no catch-up burst over an exact long-term average after overruns. The
remaining 18-40 ms stalls occur before the limiter can wait and therefore need
separate renderer/modlist investigation. Average FPS alone must not be used as
proof of smooth frametimes.

Facial speech animation was confirmed on the restored-upstream baseline before
this work. No FaceGen or phoneme code was added or gated.
