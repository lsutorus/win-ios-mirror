# win-ios-mirror

Lightweight, open-source Windows desktop application that mirrors an iPhone screen via AirPlay and lets you control it directly with your PC mouse and keyboard inside the mirrored window.

## Architecture

- **UI & Build:** C++17 / Qt6 (`Core`, `Network`, `Widgets`), CMake + Ninja, project-local portable MSYS2 (`UCRT64`, extracted to `.toolchain/msys64`, gitignored).
- **Mirroring Backend:** Forked `libuxplay` submodule (`lsutorus/libuxplay`, tracking UxPlay `v1.73.7`+) with a minimal patch on `uxplay_api.h` to pass our Qt widget `HWND` via `GstVideoOverlay` and emit video frame width/height callbacks (including live portrait/landscape rotation updates).
- **mDNS / Bonjour:** Reuse existing system `Bonjour Service` if present; otherwise install/start a bundled patched `mDNSResponder`. One-click **Restart Discovery** triggers a small elevated helper via `ShellExecuteW(..., L"runas", ...)` only for service control operations (keeping the main app unprivileged) and re-registers AirPlay.
- **Control Mode & Input Mapping:**
  - Toggle via toolbar button, click-to-toggle, or `Ctrl+Alt+Space`.
  - Uses Win32 Raw Input (`WM_INPUT`) for relative mouse deltas **plus** a `WH_KEYBOARD_LL` low-level keyboard hook active only during Control Mode so `Win↔Cmd` shortcuts do not trigger the Windows Start menu / Copilot / language switcher.
  - Computes `ClipCursor` bounds in **physical pixels** directly from native `HWND` (`GetClientRect` + `ClientToScreen`) and updates live when the iPhone rotates or the window resizes/moves across DPI monitors.
  - Hides the cursor (`ShowCursor(FALSE)` / `Qt::BlankCursor`) while captured and unconditionally releases the hook + `ClipCursor(nullptr)` on `WM_ACTIVATEAPP`, `WM_KILLFOCUS`, exit, or crash.
  - `HidReport` includes a **sensitivity multiplier** and **natural scroll inversion** toggle for tuning iOS AssistiveTouch responsiveness, plus `Win↔Cmd` / `Alt↔Opt` modifier mapping.
- **Input Transport (`IInputInjector`):**
  - **Primary (Confirmed Live):** Native Windows 11 **WinRT `GattServiceProvider` (`WinRtHogpInjector`)** — verified end-to-end on Windows 11 Build 26300 (`Intel(R) Wireless Bluetooth(R)` `USB\VID_8087&PID_0033`) with iPhone AssistiveTouch. Uses `0x1812` (HOGP) + `0x180F` (Battery) alongside Windows's built-in `0x180A` (Device Info), with zero extra hardware, zero WSL2, and zero custom drivers.
    - **Composite HID Report Map from day one** (to avoid iOS GATT Report Map caching issues):
      - Report ID `1`: Mouse (buttons, relative `dx`/`dy`, wheel)
      - Report ID `2`: Keyboard (modifiers + 6-key rollover, `Win↔Cmd` / `Alt↔Opt`)
      - Report ID `3`: Consumer Control (Home, Lock, Volume, App Switcher, etc.)
    - **Input Coalescing:** Coalesce/throttle `WM_INPUT` relative mouse deltas at ~60–100 Hz before calling `NotifyValueAsync` so the WinRT BLE notification queue stays responsive and never backs up.
  - **Future Optional Stub:** `SerialHidInjector` for an ESP32-S3 / RP2040 USB-Serial BLE HID bridge.
  - *(Investigated & ruled out/deferred: Winsock `AF_BTH` Classic HID L2CAP `bind()` fails with `WSAENETDOWN (10050)`; WSL2 + Google Bumble over `libusb` is no longer needed because native WinRT works directly.)*

## Repository Structure

```text
win-ios-mirror/
├── CMakeLists.txt
├── LICENSE                          # GPL-3.0
├── NOTICE                           # Apple Apache-2.0 notice for bundled mDNSResponder (Milestone 5)
├── README.md
├── .gitmodules                      # third_party/libuxplay -> lsutorus/libuxplay
├── third_party/
│   ├── libuxplay/                   # git submodule (fork of leapbtw/libuxplay @ v1.73.7 + overlay hook)
│   └── mdnsresponder-patches/       # 2881.patch adapted from leapbtw/uxplay-windows
├── src/
│   ├── app/
│   │   ├── main.cpp
│   │   ├── MainWindow.h/.cpp        # minimal shell: VideoViewport + toolbar + tray + Restart Discovery
│   │   ├── VideoViewport.h/.cpp     # Qt widget hosting GstVideoOverlay HWND + Raw Input + WH_KEYBOARD_LL + physical ClipCursor
│   │   └── resources.rc
│   ├── mirror/
│   │   ├── AirPlayWorker.h/.cpp     # QThread wrapping uxplay_api.h (start/stop, HWND, queued frame-size signals)
│   │   └── LetterboxMapper.h/.cpp   # pure geometry helper in physical pixels for dynamic portrait/landscape rect
│   ├── input/
│   │   ├── IInputInjector.h         # transport interface (mouse, keyboard, status)
│   │   ├── HidReport.h              # composite HID reports (ID 1 Mouse, ID 2 Keyboard, ID 3 Consumer), sensitivity, scroll inversion, Win<->Cmd/Alt<->Opt
│   │   ├── MockLogInjector.h/.cpp   # logs HID reports for capture/mapping tests
│   │   ├── WinRtHogpInjector.h/.cpp # PRIMARY: native WinRT 0x1812 + 0x180F with ~60–100 Hz delta coalescing
│   │   └── SerialHidInjector.h/.cpp # optional future stub for ESP32-S3 / RP2040 USB-Serial bridge
│   └── mdns/
│       └── MdnsManager.h/.cpp       # detect Bonjour / elevated runas helper for install & Restart Discovery
├── tools/
│   └── hid-probe/                   # standalone Python (uv .venv) WinRT/Winsock feasibility & live mouse tests
├── scripts/
│   ├── build.ps1                    # uses project-local .toolchain/msys64 (no global install)
│   ├── build-bonjour.ps1            # adapted from uxplay-windows
│   ├── collect-runtime-dependencies.ps1
│   ├── resolve-gstreamer-plugins.py
│   └── verify-bundle.ps1
└── packaging/
    └── gstreamer-features.txt
```

## Milestone Plan

1. **Milestone 1 — Feasibility Probe & Local Build Setup** *(in progress — WinRT probe PASSED live on iPhone!)*
   - ~~Run `tools/hid-probe/hid_probe.py` and `winrt_hogp_mouse_test.py` in `.venv`~~ — **Confirmed:** `0x1812` + `0x180F` + system `0x180A` pairs cleanly with iOS AssistiveTouch (`max_pdu=527`, `1,725+` consecutive `SUCCESS` notifications).
   - Extract portable MSYS2 base archive into `.toolchain/msys64` (gitignored, no global `PATH` changes).
   - Fork `leapbtw/libuxplay` to `lsutorus/libuxplay` and confirm local build of `libuxplay` (`v1.73.7`).
2. **Milestone 2 — Embedded Video Spike**
   - Patch `lsutorus/libuxplay` with `uxplay_set_video_hwnd` and frame-size callbacks.
   - Render `d3d11videosink`/`d3d12videosink` directly inside `VideoViewport` with dynamic rotation/resize letterboxing.
3. **Milestone 3 — Input Capture & Composite WinRT HOGP Backend Spike**
   - Implement `HidReport` (composite Report Map: ID `1` Mouse, ID `2` Keyboard, ID `3` Consumer Control; sensitivity multiplier, natural scroll inversion, `Win↔Cmd` / `Alt↔Opt`), `LetterboxMapper` (physical pixels), `IInputInjector`, `MockLogInjector`, and `WinRtHogpInjector` (with ~60–100 Hz mouse delta coalescing).
   - Verify mouse, keyboard, and consumer keys end-to-end with iPhone AssistiveTouch before stitching into the mirror window.
4. **Milestone 4 — Integration & Reliability Polish**
   - Wire `VideoViewport` Control Mode (`WM_INPUT` + `WH_KEYBOARD_LL` + physical-pixel `ClipCursor` + cursor hiding + safe teardown on focus loss/exit) to `IInputInjector`.
   - Implement `MdnsManager` with elevated `runas` helper + tray icon + one-click **Restart Discovery**.
5. **Milestone 5 — Packaging & Open-Source Release**
   - Bundle Qt/GStreamer runtime deps, run isolated self-test, and include both `GPL-3.0` `LICENSE` and Apple's `Apache-2.0` `NOTICE` file for `mDNSResponder`.

## License

Licensed under the **GNU General Public License v3.0 (GPL-3.0)** — see [LICENSE](LICENSE). Bundled `mDNSResponder` components (when packaged) are subject to Apple's Apache-2.0 license notice.
