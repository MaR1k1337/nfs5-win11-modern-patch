<div align="center">

# 🏎️ NFS: Porsche Unleashed — Win11 Modern Patch & Mod

**Native x86 Windows 10/11 compatibility fix, High-Refresh FPS Unlock (144/165/240 Hz+), true Borderless Full HD (1920×1080), video/crash fixes, Wi-Fi LAN setup, and sandbox trainer for *Need for Speed: Porsche Unleashed* (2000).**

[![Release](https://img.shields.io/github/v/release/MaR1k1337/nfs5-win11-modern-patch?style=for-the-badge&color=2ea44f&label=Release)](https://github.com/MaR1k1337/nfs5-win11-modern-patch/releases/latest)
[![Platform](https://img.shields.io/badge/Platform-Windows%2010%20%2F%2011-0078D6?style=for-the-badge&logo=windows11&logoColor=white)](#installation)
[![Arch](https://img.shields.io/badge/Arch-x86%20(32--bit)-blue?style=for-the-badge)](#building-from-source)
[![Language](https://img.shields.io/badge/C%2B%2B-17-00599C?style=for-the-badge&logo=cplusplus&logoColor=white)](#building-from-source)
[![License](https://img.shields.io/github/license/MaR1k1337/nfs5-win11-modern-patch?style=for-the-badge&color=orange)](LICENSE)

<br />

[⬇️ Download Latest Release](https://github.com/MaR1k1337/nfs5-win11-modern-patch/releases/latest) &nbsp;•&nbsp;
[✨ Features](#-windows-11-engine--crash-fixes) &nbsp;•&nbsp;
[🎮 Controls](#-in-game-controls) &nbsp;•&nbsp;
[🌐 Wi-Fi / LAN Guide](#-local-wi-fi--lan-multiplayer-windows-11) &nbsp;•&nbsp;
[🛠️ Build](#-building-from-source)

</div>

---

## 📖 Overview

**Need for Speed: Porsche Unleashed** (also known as *Need for Speed: Porsche 2000*) suffers from numerous engine, graphics, memory, and DirectPlay bugs on modern Windows 10/11 systems — including black-screen intro videos, instant crashes on clicking **Continue**, sun lens-flare crashes, broken 125%/150% DPI scaling, multi-core stutters, and slow fullscreen mode switching.

This project provides a **zero-dependency, native C++ x86 DLL + 1-click launcher** (`nfs5_loader.exe` + `nfs5_internal.dll`) that patches the game in memory from frame 0 without permanently modifying `Porsche.exe` or `dx7z.dll`, plus an optional toggleable HUD with Freecam, Car Flight, On-Rails Autopilot, and Smooth Grip-Stabilized Nitro.

> **Target Build:** *Need for Speed: Porsche Unleashed* — PowerUpdate v3.5+ (`Porsche.exe`, `Drivers\dx7z.dll`).

---

## ✨ Windows 11 Engine & Crash Fixes

All engine fixes activate automatically on launch via `nfs5_loader.exe`:

| Fix | Problem on Windows 10/11 | Solution |
| :--- | :--- | :--- |
| **True Borderless 1920×1080** | Slow fullscreen mode-switching, alt-tab freezes, black letterbox bars | Forces `dx7z.dll` native windowed mode inside a borderless desktop window with hardware-stretched `_THRASH_pageflip` and `WIDESCREEN=0` |
| **High-Refresh FPS Unlock (165 Hz+)** | Legacy Win11 `ddraw.dll` emulates `WaitForVerticalBlank` at 60 Hz + `GetFlipStatus` 1M-iteration spin stall | Patches `_THRASH_sync(2)` (`+0x13AB`) & skips windowed `GetFlipStatus` spin (`+0x9A1D`) + hybrid QPC frame pacer auto-matched to monitor refresh rate (`60`–`500 Hz`) or Uncapped (`MAX`), with decoupled fixed-tick physics |
| **Zero-Lag Cached HUD Overlay** | Frequent GDI allocations & `SetWindowPos` calls cause Win11 DWM micro-stutter | Pre-cached GDI offscreen bitmap/brushes, dirty-checked repaints (`≤ 10 Hz`, `0 Hz` when hidden), and live FPS counter |
| **Intro Videos & Loading Screen** | Black screen during EA/Porsche `.mad` movies & startup splash | Patches `dx7z.dll` backbuffer sizing (`0x33AB`/`0x33AF`) to respect requested `640×480` surfaces and forces `THRASH` 3D quad video rendering (`0x004DC1CC`) instead of deprecated Win11 DirectDraw YUV Overlay |
| **Menu Mouse Alignment** | Cursor clicks miss buttons when `640×480` menu is stretched to `1080p` | Automatic `WM_MOUSE*` & `GetCursorPos` coordinate scaling in menus |
| **`gimme.dll` Continue Crash** | Instant `0xC0000005` crash at `gimme.dll+0x1055E0` when selecting a profile | Blocks `gimme.dll` via `LoadLibraryA` IAT hook (cleanly skipped by `Porsche.exe` at `0x004DBE11`) |
| **Sun Lens-Flare Crash** | `0xC0000005` crash in `dx7z.dll+0x150DD` when the sun hits the top screen edge (`y = -2`) | Bounds-checks `_THRASH_readrect` & `_THRASH_writerect` (`+0x1E7B` / `+0x1EAB`) against active surface dimensions |
| **FE Menu ComboBox Crash** | `0xC0000005` crash at `0x004C50DA` on NULL `FEPositionableAccessor*` | Hooks `FEComboBox::Init` (`0x004C4E3A`) and supplies a safe 28-slot fallback accessor if NULL |
| **Options Menu HID Mouse Freeze** | Severe 1–2 FPS freeze in Options menu on Win11 (`DINPUT.dll` → `HID.DLL` re-enumerates all HIDs every frame) | Hooks and caches `FillDIDeviceInfo` (`0x0056FDB0` at `0x532EE4`/`0x537596`/`0x55FF3F`) per DirectInput device pointer |
| **High-DPI Scaling Fix** | 125%/150% laptop scaling crops the viewport | Enables `PER_MONITOR_AWARE_V2` DPI awareness before window creation |
| **>2 GB RAM Texture Fix** | Blurry textures / heap errors due to signed 32-bit RAM check | Caps `GlobalMemoryStatus` at 512 MB via IAT hook |
| **Multi-Core Stability** | Random race-condition crashes, audio glitches, and LAN desyncs | Pins `Porsche.exe` to Core 0 (`SetProcessAffinityMask(1)`) and enables 1 ms timer resolution (`timeBeginPeriod(1)`) |

---

## 🎮 Sandbox Mod & In-Game Controls

Includes a compact, double-buffered, flicker-free overlay HUD that works in both **Menus** and **Races** (hide/show anytime with **`INSERT`**):

| Key | Feature | Description |
| :--- | :--- | :--- |
| **`INSERT`** | Toggle HUD | Show or hide the compact top-left overlay |
| **`Ctrl + F1`** | Fly Car | Smooth mouse-steered 3D car flight (`WASD` move, `Space`/`R` up, `Ctrl`/`F` down, `Shift` fast, hold `Alt` to free cursor) |
| **`Ctrl + F3`** | 360° Freecam | Free-roaming camera (`Mouse` look, `IJKL` move, `U`/`O` up/down, `Shift` fast) |
| **`Ctrl + F4`** | Active Road-Graph Autopilot | Uses `Porsche.exe`'s native `Track::AdvanceSlice` (`0x004817D0`) junction/segment graph to follow open circuits across multi-branch tracks without ever hitting closed-off barriers, with zero drift and overtaking |
| **`X`** *(hold)* | Smooth Nitro | Progressive grip-stabilized acceleration (aligns velocity with steering to prevent spinouts; pauses on brake) |
| **`Ctrl + F8`** | Speed Boost Toggle | Continuous smooth boost with active anti-drift grip lock and turn-rate throttling |
| **`Ctrl + F9`** | FPS Mode | Cycles **`Monitor Hz`** (auto-detected, e.g. `165 Hz`) → **`MAX` (Uncapped)** → **`60 Hz`** |
| **`PgUp` / `PgDn`** or **`Ctrl + +/-`** | Speed / Boost Power | Adjust Autopilot & Boost speed (`0.4×` – `2.0×`, ~`75`–`380 km/h`) without conflicting with NFS5's `+/-` minimap zoom |
| **`Ctrl + F5` / `Ctrl + F6`** | Save / Load Position | Save current car position & orientation and teleport back anytime |
| **`Ctrl + F7`** | Teleport to Cam / Hop | Teleports car to Freecam position (or hops `+15 m` up if Freecam is off) |
| **`Ctrl + F10`** | Clean Unload | Restores all hooks, patches, timers, and unloads `nfs5_internal.dll` safely |

---

## 📦 Installation

1. Download **`NFS5-Win11-Modern-Patch-v1.0.6.zip`** from the [**Latest Release**](https://github.com/MaR1k1337/nfs5-win11-modern-patch/releases/latest) page.
2. Extract all files directly into your *Need for Speed: Porsche Unleashed* folder (next to `Porsche.exe`):
   - `nfs5_loader.exe`
   - `nfs5_internal.dll`
   - `Setup_Win11_LAN.bat` *(optional — for Windows 11 DirectPlay & Wi-Fi LAN)*
3. Launch the game by running **`nfs5_loader.exe`**!
   - If `Porsche.exe` is not running, `nfs5_loader.exe` starts it suspended, injects `nfs5_internal.dll` before `WinMain` (so all Win11 fixes apply from frame 0), and resumes immediately.
   - If `Porsche.exe` is already running, it attaches cleanly to the existing process.

> **Tip:** To run races at crisp native **1920×1080×32**, add `/R:1920x1080` to your card entry in `3DSetup\3dsetup.ini` and select `1920×1080×32` in the in-game Graphics settings.

---

## 🌐 Local Wi-Fi / LAN Multiplayer (Windows 11)

*Need for Speed: Porsche Unleashed* uses **DirectPlay** (`dplayx.dll` / `dpwsockx.dll`) for Peer-to-Peer TCP/IP LAN races, which is disabled by default on Windows 11.

1. Right-click **`Setup_Win11_LAN.bat`** → **Run as administrator** on **both** PCs/laptops.
   - Enables Windows 11 **DirectPlay** (`Legacy Components`)
   - Adds Windows Firewall allow rules for `Porsche.exe` (TCP & UDP)
   - Registers the `dx7` driver keys in the registry (makes copied game folders portable without reinstalling)
   - Displays your local Wi-Fi IPv4 address
2. Disable any active VPNs during local play so both devices communicate directly over your router.
3. Launch the game via **`nfs5_loader.exe`** on both machines:
   - **Host:** `Multiplayer → Peer-to-Peer → Create Game`
   - **Join:** `Multiplayer → Peer-to-Peer → Enter Host IPv4 → Join`

---

## 🛠️ Building from Source

### Requirements
- **Visual Studio 2022 / 2026** with **Desktop development with C++** (x86 MSVC toolset + Windows SDK)

### Build Steps
```bat
git clone https://github.com/MaR1k1337/nfs5-win11-modern-patch.git
cd nfs5-win11-modern-patch
build.bat
```
Compiled binaries are output to `dist\nfs5_internal.dll` and `dist\nfs5_loader.exe`.

---

## 📁 Project Structure

```text
nfs5-win11-modern-patch/
├── src/
│   ├── nfs5_internal.cpp     # Native x86 Win11 fixes, dx7z patches, hooks & HUD mod
│   └── nfs5_loader.cpp       # 1-click suspended-launch injector & smart launcher
├── scripts/
│   └── Setup_Win11_LAN.bat   # DirectPlay, Firewall & portable registry helper
├── build.bat                 # Automated MSVC x86 build script
├── LICENSE                   # MIT License
└── README.md
```

---

## ⚖️ Disclaimer & License

This project is an independent community compatibility patch and single-player/LAN research tool. It does not include any copyrighted game files from *Need for Speed: Porsche Unleashed* (Electronic Arts).

Licensed under the [**MIT License**](LICENSE).
