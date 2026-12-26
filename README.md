# win-ios-mirror

Lightweight, open-source Windows 11 desktop application that mirrors an iPhone screen via AirPlay and lets you control it directly with your PC mouse and keyboard inside the mirrored window — **no extra hardware, no WSL2, no custom drivers, and no global installs required.**

## Features

- **Ultra-low-latency embedded AirPlay mirroring:**
  - Built on a forked `libuxplay` (UxPlay `v1.73.7`+) embedded straight into a native Qt6 `HWND` via synchronous `GstVideoOverlay` (`prepare-window-handle`) — zero window flashing.
  - Zero-copy/low-latency Direct3D pipeline: `-vsync no`, `-fps 60`, `nvh264dec max-display-delay=0` (or `d3d11h264dec` / `d3d12h264dec` / `avdec_h264`), skips `videoscale` on D3D11/D3D12 sinks, removes pre-parser `queue`, `async=false render-delay=0` (plus `direct-swapchain=true` on D3D12), and `TCP_NODELAY` on the AirPlay TCP socket.
  - Live portrait ↔ landscape rotation handling with exact physical-pixel letterboxing (`GetClientRect` + `ClientToScreen`).
- **Native Windows 11 BLE HID Control (no extra hardware):**
  - Uses native **WinRT `GattServiceProvider`** (`0x1812` HID-over-GATT + `0x180F` Battery alongside Windows's built-in `0x180A` Device Info) with C++/WinRT.
  - **Composite HID Report Map** from day one (avoids iOS GATT caching issues):
    - Report ID `1`: Mouse (buttons, relative `dx`/`dy`, wheel)
    - Report ID `2`: Keyboard (6KRO + modifiers)
    - Report ID `3`: Consumer Control (Volume, etc.)
  - Coalesces `WM_INPUT` relative mouse deltas at **90 Hz** while flushing clicks, keyboard, and consumer reports immediately.
  - Optional `SerialHidInjector` stub kept for future ESP32-S3 / RP2040 hardware bridges.
- **Safe Control Mode:**
  - Click inside the video frame, click **Control OFF**, or press **`Ctrl+Alt+Space`** to toggle.
  - Uses Win32 Raw Input (`WM_INPUT`) + a **`WH_KEYBOARD_LL`** hook (active **only** while captured) so `Win+Space` / `Win` shortcuts go to iOS without popping up the Windows Start menu or Copilot.
  - **`Alt+Tab`** releases Control Mode and passes straight to Windows; **`Win+Tab`** stays mapped to iOS App Switcher.
  - Hides the cursor (`ShowCursor` + `Qt::BlankCursor`), clips it in **physical pixels** to the active letterboxed video rect (updating live on resize/move/rotation), and unconditionally releases hook + clip + held inputs on focus loss, minimize, exit, or crash.
  - Tunable **Sens** multiplier (`0.25–4.00x`), **NatScroll** inversion, and **Win→Cmd** modifier mapping (persisted via `QSettings`).
- **Bonjour / mDNS Reliability:**
  - Reuses existing system `Bonjour Service` if present; otherwise installs the bundled patched `mDNSResponder.exe` via an elevated `runas` helper.
  - One-click **Restart Discovery** button (toolbar & system tray) restarts `Bonjour Service` via UAC and re-registers AirPlay cleanly.

## Quick Start (iPhone Setup)

1. Turn ON **Settings → Accessibility → Touch → AssistiveTouch** on your iPhone.
2. Launch `win-ios-mirror.exe`.
3. In iPhone **Settings → Bluetooth**, pair with your Windows PC name (one-time).
4. In iPhone **Control Center → Screen Mirroring**, select **`win-ios-mirror`**.
5. Click inside the mirrored video (or press **Control OFF** / `Ctrl+Alt+Space`) to control your iPhone.

## Controls & Shortcuts

| Action | Control |
| --- | --- |
| Toggle Control Mode | Click video / **Control** button / `Ctrl+Alt+Space` |
| Release & switch Windows app | `Alt+Tab` |
| Spotlight Search on iPhone | `Win+Space` / **Search** toolbar button |
| Home button (toolbar) | **Home** (`Cmd+H`) |
| Volume Up / Down | **Vol+** / **Vol-** toolbar buttons |
| Restart AirPlay discovery | **Restart Discovery** (toolbar or tray icon) |

## CLI Options

```text
win-ios-mirror.exe [options]
  -n, --name <name>       AirPlay receiver name (default: win-ios-mirror)
  -s, --sink <sink>       d3d11videosink (default) or d3d12videosink
      --decoder <elem>    H.264 decoder pipeline element (default: "nvh264dec max-display-delay=0")
                          Non-NVIDIA GPUs: pass --decoder d3d11h264dec (or avdec_h264)
      --res <WxH@FPS>     Display mode hint, e.g. 1280x720@60 or 1920x1080@60
      --mock-input        Log HID reports instead of advertising BLE HID
```

Example (D3D12 direct swapchain + lower Wi-Fi encode load):
```powershell
.\win-ios-mirror.exe -s d3d12videosink --res 1280x720@60
```

## Building & Packaging from Source

All toolchains stay **project-local and gitignored** (`.venv/`, `.toolchain/msys64/`, `.toolchain/bonjour-sdk/`) — nothing is installed globally or added to your system `PATH`.

```powershell
# 1. Build project-local Bonjour SDK (requires Visual Studio 2022 C++ tools)
.\scripts\build-bonjour.ps1 -Architecture x64

# 2. Build, collect runtime deps, run isolated self-test, and create portable ZIP
.\scripts\package-portable.ps1
# Output: out\x64\artifacts\win-ios-mirror-x64-portable.zip
```

## Repository Structure

```text
win-ios-mirror/
├── CMakeLists.txt
├── LICENSE                          # GPL-3.0
├── NOTICE                           # Apple Apache-2.0 / BSD-3 notice for mDNSResponder + third-party licenses
├── README.md
├── .gitmodules                      # third_party/libuxplay -> lsutorus/libuxplay
├── third_party/
│   ├── libuxplay/                   # forked UxPlay v1.73.7 + GstVideoOverlay hook + low-latency patches
│   └── mdnsresponder-patches/       # 2881.patch adapted from leapbtw/uxplay-windows
├── src/
│   ├── app/                         # MainWindow, VideoViewport, InputCaptureController, main
│   ├── mirror/                      # AirPlayWorker, LetterboxMapper
│   ├── input/                       # IInputInjector, HidReport, WinRtHogpInjector, MockLogInjector, SerialHidInjector
│   └── mdns/                        # MdnsManager (detect Bonjour / elevated runas helper)
├── tools/
│   ├── hid-probe/                   # standalone Python (uv .venv) WinRT/Winsock feasibility & live mouse tests
│   └── input-spike/                 # standalone C++ console spike for composite Mouse/Keyboard/Consumer HID
├── packaging/
│   └── gstreamer-features.txt       # stable GStreamer element names staged into the portable bundle
└── scripts/
    ├── build-bonjour.ps1
    ├── package-portable.ps1
    ├── run-dev.ps1
    └── run-input-spike.ps1
```

## License

Licensed under the **GNU General Public License v3.0 (GPL-3.0)** — see [LICENSE](LICENSE).
Bundled `mDNSResponder` components are subject to Apple's Apache-2.0 / 3-Clause BSD terms — see [NOTICE](NOTICE).
