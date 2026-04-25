# SnipR

SnipR is a native Windows screen recorder focused on region capture performance.

Current implementation targets `Windows 10/11` and uses a `C++20 + Win32 + CMake` stack with `DXGI Desktop Duplication`, `WASAPI`, and `Media Foundation`.

## Current Features

- Screen region selection by drag
- Window hover highlight during selection
- Click-to-select a window as the recording region
- Region recording to `MP4`
- System audio capture
- Optional microphone capture
- Tray icon and global hotkeys
- Recording status mini overlay with timer and stop action
- Recording region overlay that stays visible while recording
- Configurable output folder

## Current Hotkeys

- `Ctrl+Shift+R`: start region selection
- `Ctrl+Shift+S`: stop recording

## Current Architecture

- `src/app`: application lifecycle, tray, hotkeys, state flow
- `src/capture/video`: `DXGI Desktop Duplication` capture
- `src/capture/audio`: `WASAPI` loopback and microphone capture
- `src/encoding`: `Media Foundation` MP4 sink writer
- `src/recording`: recording session and timing loop
- `src/ui`: selection overlay, recording overlays, tray integration
- `src/config`: local config persistence
- `src/platform`: COM, Media Foundation, logging helpers

## Build Requirements

- Windows 10 or Windows 11
- Visual Studio with MSVC C++ toolchain
- CMake 3.24+
- Windows SDK

## Build

```powershell
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Debug
```

Output executable:

```text
build/Debug/SnipR.exe
```

## Run

Launch `SnipR.exe`, then use the tray icon or hotkeys.

Default behavior:

- app starts in tray
- select region with `Ctrl+Shift+R`
- stop recording with `Ctrl+Shift+S`
- output is written to the configured folder

## Logs

Runtime logs are written to:

```text
%TEMP%\SnipR.log
```

## Current Known Issues

- Some `Media Foundation` encoder configurations still reject certain video input sizes with `0xC00D36B4`
- Recording overlay and region overlay behavior still need more polish
- Multi-monitor behavior is not fully handled
- Audio/video sync and encoder fallback paths still need hardening

## Git Status

This repository currently has no configured Git remote in the local clone.
If you want me to push to GitHub, provide the repository URL and I will add the remote and push the branch.
