# FNV Display Tweaks

Date: 2026-08-27

## Architecture

`FNVDisplayTweaks.dll` is an xNVSE presentation and window-management plugin.
In the tested compatibility stack, it runs beside an upstream timing-fix DLL:

- NVTF remains the sole owner of the game clock, simulation delta, movement,
  animation, physics, and lip sync.
- FNV Display Tweaks owns the D3D9 presentation parameters, borderless window,
  monitor-sized upscale, cursor/focus behavior, and Present diagnostics.
- The companion has no timer or FaceGen hook.

There is currently no in-game configuration menu. Users configure
`Data\NVSE\Plugins\FNVDisplayTweaks.ini`.

## Render resolution and borderless upscale

The selected render resolution and the physical output window are independent:

```ini
[Render]
Borderless=1
BorderlessUpscale=1
SizeToMonitor=1
Resolution=1920x1080
```

This example renders at 1920x1080, creates a monitor-sized borderless window,
and lets D3D9 scale the backbuffer to that window. `Resolution=0x0` uses the
resolution from FalloutPrefs.ini. Set an explicit value such as 1920x1080 to
choose the internal backbuffer used for borderless upscaling.

Use an internal resolution with the same aspect ratio as the monitor until an
aspect-preserving scaling mode is implemented. The current D3D9 presentation
path stretches mismatched aspect ratios.

## Resolution propagation A/B

Changing only `D3DPRESENT_PARAMETERS::BackBufferWidth` and
`BackBufferHeight` produced a real 1440x810 backbuffer, but Fallout retained
1920x1080 for UI layout. The right-side main-menu controls were consequently
outside the smaller backbuffer.

A later first-Present correction synchronized two renderer dimension pairs but
still left a menu clip rectangle cached at the old size. An early override of
the two `NiDX9Renderer::Create` resolution arguments made all four known
renderer dimensions agree, but the 1600x900 visible test still shifted the
right-aligned menu and clipped `Downloadable Content`. That failed run is
retained at:

`runtime/private/startup-smoke-20260827T210440Z-1563118/`

Its diagnostics prove why renderer-only agreement was not sufficient:

```text
event=resolution-create-hook status=installed address=00E72E60
event=render-resolution status=resolved base=1600x900 internal=1600x900
event=window-created status=ready mode=borderless physical=3840x2160 position=0,0 internal=1600x900
event=d3d9-create-device result=00000000 backbuffer=1600x900 windowed=1 interval=1 caller=00E73204
event=game-resolution status=synchronized previous=1920x1080 internal=1600x900 fields=6D4,6D8,A98,A9C
```

The passing implementation instead hooks Fallout's imported
`GetPrivateProfileIntA` and `GetPrivateProfileStringA` functions during xNVSE
plugin preload. `Display/iSize W` and `Display/iSize H` are virtualized when an
explicit resolution is selected. In borderless mode, `Display/bFull Screen` is
also virtualized to `0`. This makes the preference collection, UI layout, clip
rectangles, renderer, and other renderer plugins see a coherent windowed
configuration before D3D9 device creation. The user's Fallout INIs are not
modified.

The replacement 1600x900 visible A/B is retained at:

`runtime/private/startup-smoke-20260827T211517Z-1571313/`

Its diagnostics report:

```text
event=render-resolution status=resolved base=1600x900 internal=1600x900
event=resolution-preference source=GetPrivateProfileIntA key=height original=1080 override=900
event=resolution-preference source=GetPrivateProfileIntA key=width original=1920 override=1600
event=resolution-consistency status=consistent preferences=1 requested=1600x900 internal=1600x900
event=window-created status=ready mode=borderless physical=3840x2160 position=0,0 internal=1600x900
event=d3d9-create-device result=00000000 backbuffer=1600x900 windowed=1 interval=1 caller=00E73204
```

The user confirmed that this build behaves normally and that the main-menu
alignment/clipping regression is gone. The consistency check fails closed: if
both preference overrides are not observed or the device request disagrees,
the companion keeps Fallout's requested backbuffer instead of forcing a
partially propagated resolution.

## Fullscreen-state ownership and NVR compatibility

An initial real-modlist test forced only the final D3D9 presentation parameters
to windowed mode. The profile still contained `bFull Screen=1`, so New Vegas
Reloaded observed a fullscreen game setting while the actual device was
windowed. Alt-Tab then visually paused or froze only when NVR was enabled.
Changing the profile to `bFull Screen=0` fixed the behavior, isolating the
inconsistent early setting as the cause.

The plugin now overrides `bFull Screen` through both imported Win32 INI read
paths whenever `Borderless=1`, while retaining the renderer-side windowed
guard. A bounded main-loop test kept the fixture's original fullscreen value
unchanged and recorded:

```text
event=fullscreen-preference source=GetPrivateProfileIntA original=1 override=0 reason=borderless
event=d3d9-create-device result=00000000 backbuffer=1920x1080 windowed=1 interval=1 caller=00E73204
```

That test passed 30 frames at
`runtime/private/display-tweaks-smoke-20260828T032914Z-1722104/`. A live
modlist run with NVR enabled produced the same `original=1 override=0` evidence
and created a 1920x1080 backbuffer in a 3840x2160 borderless window. The user
confirmed that Alt-Tab and background rendering work correctly in this final
NVR-enabled configuration.

This follows the relevant part of SSE Display Tweaks' documented model:
`Resolution` overrides the game's `iSize W` and `iSize H` preferences, while
borderless upscale reports the internal swap-chain size to the game and
stretches the physical window to the monitor. This companion deliberately does
not implement a separate percentage multiplier: users select the internal
resolution directly with `Resolution=WIDTHxHEIGHT`.

## Cleanup verification

The active CMake project compiles only FNV Display Tweaks. The
historical experimental source under `nvtf/` is not referenced by the build;
runtime tests pair the plugin with a pinned, untouched upstream fixture. The
plugin carries its own minimal game-state declaration instead of compiling a
historical implementation file.

Three bounded 30-frame regressions were run after the cleanup:

| Case | Evidence | Result |
|---|---|---|
| Explicit 1600x900 borderless upscale | `runtime/private/startup-smoke-20260827T232516Z-1629470/` | Preferences, requested device, internal state, and 1600x900 backbuffer were consistent; physical window was 3840x2160. |
| Invalid explicit resolution | `runtime/private/startup-smoke-20260827T232536Z-1630063/` | Logged the invalid value and safely used FalloutPrefs' 1920x1080 dimensions. |
| Presentation pass-through | `runtime/private/startup-smoke-20260827T232559Z-1630659/` | With borderless and overrides disabled, the D3D9 device remained fullscreen (`windowed=0`). |

The pass-through case caught and verifies the fix for an earlier companion
error that silently forced `D3DPRESENT_PARAMETERS::Windowed=TRUE` even when
`Borderless=0`.

## Presentation cadence status

The diagnostics now separate Present-call interval, time blocked inside
`IDirect3DDevice9::Present`, work after the prior Present, xNVSE main-loop rate,
visible FNV menu transitions, and changes to Fallout's `TimeGlobal` state.
Timer sums are accumulated only
when `TimeGlobal::uiLastTime` changes, so repeated observations of one timer
state cannot inflate the reported game-time rate.

The following visible A/Bs used the restored-upstream NVTF DLL, the same
1600x900 internal/3840x2160 physical resolution, and no FaceGen or simulation
hook:

| Presentation control | Present result | Timer result | Retained run |
|---|---|---|---|
| Immediate, no limiter | 163-165 Hz; normally 0.35-0.38 ms or 9.6-10.1 ms | 62-63 state changes/s; approximately 1.00 game second/s | `runtime/private/startup-smoke-20260827T214114Z-1592951/` |
| Immediate, MangoHud 120 | 120.00 Hz average; about 55 sub-2 ms and 55 12-25 ms intervals/s | 62-63 changes/s; approximately 1.00 game second/s | `runtime/private/startup-smoke-20260827T214236Z-1594123/` |
| Immediate, transient strict 120 minimum | about 112.5 Hz; 8.333 ms minimum and 8.88 ms average | 62-63 changes/s; approximately 1.00 game second/s | `runtime/private/startup-smoke-20260827T214004Z-1591907/` |

The transient internal limiter added extra read-only phase measurements before
it was removed. Alternate frames reached the limiter after about 0.36 ms and
9-10 ms. It could wait roughly 8 ms on the fast half, but the slow half had
already missed an 8.333 ms deadline. Changing only inherited VSync to immediate
made Present itself approximately 0.005 ms but did not raise the strict
limiter above about 112.5 FPS. Changing only the wait primitive from a waitable
timer to SSE Display Tweaks' deadline-spin strategy also did not change the
result. This rules out VSync blocking and timer wake precision as the cause.

A 120 FPS counter can therefore conceal a strongly alternating Present-call
cadence on this fixture. Producing uniform 8.333 ms calls at the rejected
pre-/post-Present placements would require catch-up/debt scheduling or deeper
render-loop decoupling. The rejected burst-debt experiment is not being
repeated.

### Main-menu utility popup

The full-modlist `All utilities installed!` message-box trace measured about
191 FPS while the popup was visible and returned to 239-240 after it closed.
Menu visibility diagnostics identified the added state as `MessageMenu`.
Present blocked for only about 0.005 ms, while pre-Present work averaged about
5.23 ms; 172 of 192 loops arrived after the 240 Hz deadline. The popup is
therefore UI-workload-bound rather than capped by VSync or this plugin.

With high-frequency DLL diagnostics disabled, a 28-second external MangoHud
capture contained repeated steady 239-241 FPS windows at approximately
4.167 ms and usually 0.03-0.15 ms standard deviation. Its large stalls were
limited to menu/load transitions. The capture is retained under
`runtime/private/mangohud-clean-ab-20260828/`. The diagnostic writer was also
corrected to stop calling `FlushFileBuffers` after every line, which could
otherwise inject storage-scheduler stalls into a 4.167 ms acceptance test.

The plugin's one 240 FPS ceiling applies at the normal xNVSE main-loop boundary
and does not install a lower hidden menu limit. FNV uses a nested render path
during real game loading. A steady sample delivered 21 main-thread loading
Presents and 11 secondary-thread Presents while no normal loop completed:
31.31 Hz overall, 0.006 ms average Present blocking, and 31.931 ms average work
outside Present.

Native analysis found no 30 FPS wait to remove. The loading renderer's interval
field is initialized to `0.0`, and zero bypasses its elapsed-time threshold; it
therefore Presents after every completed loading-work iteration. The apparent
30 FPS ceiling is the approximately 32 ms iteration cost in this modlist, not a
VSync or FNV Display Tweaks limiter. Read-only cadence diagnostics expose the
live field as `loading-render-interval-s`; changing the normal-loop limit cannot
speed this nested work path. The first visible trace with this diagnostic read
`0.000000` during a 32.59 Hz load whose work outside Present averaged 30.676 ms.

The modlist's independent JohnnyGuitar option was verified at instruction
level. It writes an integer millisecond deadline at `0x0078D4A4`: 40 FPS writes
25 ms, 240 writes 4 ms, and a temporary 1000 control writes 1 ms. The 40 to 240
change removed the actual 40 FPS cap. The 4 ms to 1 ms A/B did not raise the
remaining light loading phase above roughly 190-198 FPS, so the option was
restored to 240 and is not the source of that residual workload ceiling.

Later caller/topology diagnostics established exactly one Present per xNVSE
main-loop iteration, always from `FalloutNV.exe+00A7CCE3`, in the controlled
fixture and full modlist. That new evidence enabled a distinct limiter at
xNVSE's earlier `MainGameLoop` message rather than either rejected Present
placement. It resets its reference time after an overrun and cannot issue a
catch-up burst. Full 0/120/144/165/180/240 validation and limitations are in
`framerate-limiter-validation.md`.

## Test limitation

Post-post-load works with the headless gamescope harness. A headless main-loop
attempt on 2026-08-27 lost its Xwayland connection before Fallout called
`CreateDevice`; it is retained at
`runtime/private/startup-smoke-20260827T204346Z-1544244/` and is not a product
failure. Render-resolution behavior requires the normal visible fixture for
end-to-end UI validation; the 1600x900 path has now passed that validation.

## Primary-source references

- Official NVTF: <https://github.com/carxt/New-Vegas-Tick-Fix>
- SSE Display Tweaks configuration and loading-limit rationale:
  <https://github.com/SlavicPotato/SSEDisplayTweaks/blob/master/SSETweaks/SSEDisplayTweaks.ini>
- Official SSE Display Tweaks configuration and resolution semantics:
  <https://github.com/SlavicPotato/SSEDisplayTweaks/blob/master/SSETweaks/SSEDisplayTweaks.ini>
- Official SSE Display Tweaks window/upscale implementation:
  <https://github.com/SlavicPotato/SSEDisplayTweaks/blob/master/SSETweaks/window.cpp>
- Official xNVSE setting definitions:
  <https://github.com/xNVSE/NVSE/blob/master/nvse/nvse/GameSettings.h>
- Official MangoHud configuration (`fps_limit`):
  <https://github.com/flightlessmango/MangoHud#hud-configuration>
