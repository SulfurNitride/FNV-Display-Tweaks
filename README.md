# FNV Display Tweaks

FNV Display Tweaks is a focused xNVSE plugin for reliable D3D9 window and display behavior. It provides selectable internal resolution, monitor-sized borderless upscale, minimize prevention, and continued gameplay and audio while the window is unfocused. Should also work with DXVK.

## Features

- Optional work-area sizing that preserves the taskbar.
- Selectable internal resolution with D3D9 borderless upscale.
- Background gameplay and audio.
- Reliable Alt+F4 fast exit.

There is no in-game configuration menu. Settings are read from `Data\NVSE\Plugins\FNVDisplayTweaks.ini`.

## Installation

Install these files in `Data\NVSE\Plugins`:

- `FNVDisplayTweaks.dll`
- `FNVDisplayTweaks.ini`

xNVSE is required. NVTF is recommended and remains the sole owner of FPS and simulation timing.

Do not install OneTweak alongside FNV Display Tweaks. If `OneTweak.dll` is visible in the active `Data\NVSE\Plugins` directory, FNV Display Tweaks logs the conflict and installs no hooks.

## Borderless upscale

The internal render resolution and physical output window are independent:

```ini
[Render]
Borderless=1
BorderlessUpscale=1
SizeToMonitor=1
Resolution=1920x1080
```

This renders at 1920x1080 and lets D3D9 scale the backbuffer into a monitor-sized borderless window. `Resolution=0x0` uses the active `FalloutPrefs.ini`; with MO2 profile-specific INI files enabled, MO2 supplies the selected profile's copy through the normal game path. When JIP LN NVSE later applies conflicting `iSize W`, `iSize H`, or `bFull Screen` values from `FalloutCustom.ini`, an explicit display-tweaks resolution and borderless mode take precedence so the UI layout and D3D9 backbuffer remain consistent. The `bBorderLess` setting is not used by this plugin. Choose an internal resolution with the monitor's aspect ratio; mismatched aspect ratios currently stretch.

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

`Monitor=Auto` follows the requested or current window location. Use `Monitor=Primary` for the primary display, or a one-based number such as `Monitor=2` for a specific enumerated display. A device name such as `Monitor=DISPLAY2` or `Monitor=\\.\DISPLAY2` remains explicit even if monitor enumeration order changes. Every detected device and its numbered index are written to the startup log. `UseWorkArea=1` sizes the borderless window to the monitor's available work area instead of covering the taskbar.

Display, work-area, and DPI changes trigger a deferred window reposition and resize without forcing a D3D9 device reset. `CursorLockRecovery=1` periodically checks the clip rectangle while the game is foreground and restores it if an overlay or another component released it.

With `RunInBackground=1`, FNV's focus-loss messages are intentionally withheld from the game window procedure so pressing the Windows key or switching windows does not open the pause menu. `FastExit=1` exits immediately on Alt+F4; avoid using it while a save operation is in progress.
