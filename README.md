# FNV Display Tweaks

FNV Display Tweaks is a focused xNVSE plugin for reliable D3D9 window and display behavior. It provides selectable internal resolution, monitor-sized borderless upscale, minimize prevention, and continued gameplay and audio while the window is unfocused. Should also work with DXVK.

## Features

- Borderless window mode sized to an automatic, primary, or numbered monitor.
- Stable monitor selection by Windows display-device name.
- Optional work-area sizing that preserves the taskbar.
- Selectable internal resolution with D3D9 borderless upscale.
- Automatic window recovery after monitor, desktop, work-area, or DPI changes.
- Cursor-confinement recovery after overlays or other components release it.
- Aspect-ratio mismatch diagnostics before borderless upscale stretches output.
- Background gameplay and audio.
- Reliable Alt+F4 fast exit.
- Build, compatibility, monitor, renderer, and non-mutating hook-health
  diagnostics for support reports.

There is no in-game configuration menu. Settings are read from
`Data\NVSE\Plugins\FNVDisplayTweaks.ini`.

## Installation

Install these files in `Data\NVSE\Plugins`:

- `FNVDisplayTweaks.dll`
- `FNVDisplayTweaks.ini`

xNVSE is required. NVTF is recommended and remains the sole owner of FPS and
simulation timing.

Do not install OneTweak alongside FNV Display Tweaks. If `OneTweak.dll` is
visible in the active `Data\NVSE\Plugins` directory, FNV Display Tweaks logs
the conflict and installs no hooks.

## Borderless upscale

The internal render resolution and physical output window are independent:

```ini
[Render]
Borderless=1
BorderlessUpscale=1
SizeToMonitor=1
Resolution=1920x1080
```

This renders at 1920x1080 and lets D3D9 scale the backbuffer into a monitor-sized borderless window. `Resolution=0x0` uses `FalloutPrefs.ini`. Choose an internal resolution with the monitor's aspect ratio; mismatched aspect ratios currently stretch.

When `Borderless=1`, the plugin virtualizes Fallout's `bFull Screen` setting to `0` during startup without rewriting the user's files. This keeps Fallout and renderer plugins on the windowed D3D9 path before device creation.

Window behavior is configured independently:

```ini
[Window]
Monitor=Auto
UseWorkArea=0
LockCursor=1
CursorLockRecovery=1
PreventMinimize=1
RunInBackground=1
FastExit=1
```

`Monitor=Auto` follows the requested or current window location. Use
`Monitor=Primary` for the primary display, or a one-based number such as
`Monitor=2` for a specific enumerated display. A device name such as
`Monitor=DISPLAY2` or `Monitor=\\.\DISPLAY2` remains explicit even if monitor
enumeration order changes. Every detected device and its numbered index are
written to the startup log. `UseWorkArea=1` sizes the borderless window to the
monitor's available work area instead of covering the taskbar.

Display, work-area, and DPI changes trigger a deferred window reposition and
resize without forcing a D3D9 device reset. `CursorLockRecovery=1` periodically
checks the clip rectangle while the game is foreground and restores it if an
overlay or another component released it.

With `RunInBackground=1`, FNV's focus-loss messages are intentionally withheld
from the game window procedure so pressing the Windows key or switching windows
does not open the pause menu. `FastExit=1` exits immediately on Alt+F4; avoid
using it while a save operation is in progress.

Windows ghosting remains enabled. Ghosting is Windows' fallback surrogate for
a window that has stopped processing messages; disabling it only hides the
`Not Responding` fallback and does not prevent a hang.

When borderless upscale uses different internal and output aspect ratios, the
plugin logs `event=aspect-ratio status=warning action=stretch-expected`. It does
not hook Present or inject a custom scaling pass; the existing D3D9 stretch
behavior remains unchanged.

## Building

GitHub Actions builds the plugin on every push to `main` and uploads
`FNVDisplayTweaks.dll` with the default INI as a workflow artifact.

For a local reproducible build:

```bash
./scripts/build-container.sh
```

The build uses four parallel jobs and writes the DLL to
`build/FNVDisplayTweaks.dll`. Compile-time geometry checks run as a required
dependency of the DLL build and cover negative-coordinate monitors, aspect
matching, and Wine's observed one-pixel cursor-clip inset.

## Diagnostics

`FNVDisplayTweaks.log` starts with the plugin version, source revision, target
architecture, supported Fallout runtime, and the resolved INI name. It also
reports the visible NVTF, NVR, OneTweak, ReShade, ENB, and D3D9 environment.
These entries describe what is visible in the active virtualized game directory;
they do not enable, disable, or configure those components.

Hook-health summaries run after xNVSE post-load and deferred initialization.
They verify the hooks installed by this plugin and report `healthy`,
`healthy-pending`, `healthy-interposed`, or `degraded`. A later top-level window
procedure is reported as interposed because compatible plugins commonly chain
window handlers. The audit is intentionally read-only: if a later plugin has
replaced any hook, FNV Display Tweaks records its owning module but does not
overwrite it.
