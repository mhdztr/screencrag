<div align="center">

# ScreenCrag

**Enterprise-grade catastrophic laptop display failure, now delivered over software.**

[![Build](https://github.com/mhdztr/screencrag/actions/workflows/build.yml/badge.svg)](https://github.com/mhdztr/screencrag/actions/workflows/build.yml)
![Platforms](https://img.shields.io/badge/platforms-Linux%20%7C%20Windows%20%7C%20macOS-111111?style=flat)
![License](https://img.shields.io/badge/license-MIT-22c55e?style=flat)
![Emotional Damage](https://img.shields.io/badge/LCD%20status-totally%20cooked-e11d48?style=flat)

*A lightweight, click-through broken laptop panel simulator with mathematically accurate COF seams, subpixel fault lines, organic liquid-crystal ink bleed, IPS backlight glow, and intermittent hardware flicker.*

*Targets **only** your built-in internal laptop display (`eDP` / `LVDS` / `DSI` / `QueryDisplayConfig` / `CGDisplayIsBuiltin`). Your external monitors remain suspiciously fine.*

<br/>

<img src="assets/preview_Wrecked.png" alt="ScreenCrag Wrecked Preset" width="88%" />

</div>

---

## Why would anyone build this?

Real hardware failure is expensive, permanent, and requires actually dropping your laptop down a staircase. **ScreenCrag** democratizes the experience at zero cost and with a panic-toggle shortcut.

Proven, peer-reviewed use cases:

- **"Hey can I borrow your laptop for 5 minutes?":** *"Yeah man sure, just ignore the right half of the screen, the T-CON ribbon has been acting up since Tuesday."* Suddenly they have their own laptop again.
- **Anti-shoulder-surfing, hardware edition:** Privacy screen filters cost $40. A violently dead 52% panel blackout with a green vertical fault line costs nothing and makes people look away out of secondhand grief.
- **Strategic upgrade lobbying:** Leave it on `CrushedCorner` during a Zoom call or in front of whoever approves the hardware budget. Do not explain it. Just sigh softly and squint at the left half of your screen.
- **Immersive broke-student / legacy-dev roleplay:** Finally experience the authentic 2016 hand-me-down laptop aesthetic on a pristine 144 Hz panel.
- **Psychological warfare at coffee shops:** Calmly write code on the surviving 48% of your display while refusing to acknowledge the glowing green laser beam splitting your laptop in half.

---

## The Six Stages of LCD Grief

All six presets are procedurally rendered pixel-for-pixel identically across **Linux, Windows, and macOS** (down to the exact same Knuth subtractive PRNG sequence, FBM ink-bleed noise, scanlines, and 1-pixel subpixel columns).

| Preset | Diagnosis | Visual |
| :--- | :--- | :---: |
| **`Subtle`** | *"Probably just a loose ribbon cable, I'll fix it this weekend."*<br/>Right ~27% mildly dimmed with crisp green vertical lines and fine scanlines. | <img src="assets/preview_Subtle.png" width="380" alt="Subtle" /> |
| **`Natural`** *(Default)* | *"Yeah I just tilt the lid a little and it's usable."*<br/>Right ~41% darkened backlit IPS panel where windows faintly ghost through, green + magenta COF seam lines, and a bottom-bezel ink pinch. | <img src="assets/preview_Natural.png" width="380" alt="Natural" /> |
| **`Purple`** | *"It started as a tiny dot yesterday, I swear."*<br/>Right ~44% violet-tinted OLED / T-CON green-channel failure with blazing magenta columns, a stray green subpixel line, and creeping oxidation clouds. | <img src="assets/preview_Purple.png" width="380" alt="Purple" /> |
| **`Severe`** | *"I don't really use the right half of my browser anyway."*<br/>Right ~50% opaque powered-on dead IPS panel (subtle charcoal backlight glow + COF segmentation) and blazing center fault lines. | <img src="assets/preview_Severe.png" width="380" alt="Severe" /> |
| **`CrushedCorner`** | *"No I didn't close the lid on my charger plug, why do you ask?"*<br/>Lower-right impact damage with a multi-lobed pitch-black & bruised-purple liquid-crystal ink pool plus crosshair row & column faults. | <img src="assets/preview_CrushedCorner.png" width="380" alt="CrushedCorner" /> |
| **`Wrecked`** | *"It still boots, stop telling me to buy a new one."*<br/>Right ~52% opaque dead panel plus a jittering horizontal bottom gate-driver strip across the entire bottom edge. | <img src="assets/preview_Wrecked.png" width="380" alt="Wrecked" /> |

---

## Features

- **100% Pixel-Identical Output Everywhere:** Linux and macOS share the C99 renderer core ([`core/damage_renderer.c`](core/damage_renderer.c)) implementing the exact same `.NET System.Random` math and compositing pipeline as the Windows C# build ([`windows/src/Program.cs`](windows/src/Program.cs)).
- **Internal Laptop Panel Only:** Automatically finds the built-in display and refuses to touch external monitors:
  - **Linux**: Wayland `wl_output` v4 / DRM sysfs (`eDP*`, `LVDS*`, `DSI*`) + X11 `XRRGetOutputInfo`. (Desktop user who feels left out? Pass `--monitor <name|0|primary>`.)
  - **Windows**: `QueryDisplayConfig` internal panel technology (`INTERNAL`, `DISPLAYPORT_EMBEDDED`, `LVDS`).
  - **macOS**: `CGDisplayIsBuiltin` with full Retina physical-pixel scaling so 1px fault lines stay razor sharp.
- **True Click-Through Overlay:** Never steals focus, never blocks clicks, sits cleanly above apps and panels:
  - **Linux Wayland**: Native `wlr-layer-shell` (`GTK_LAYER_SHELL_LAYER_OVERLAY`, Hyprland / Sway / River / Niri / KDE Plasma / Wayfire) with empty input region.
  - **Linux X11**: ARGB override-redirect window with `XFixes` click-through input shape.
  - **Windows**: `WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_NOACTIVATE` + `UpdateLayeredWindowIndirect`, plus **Cursor Under Broken Screen** via `MagShowSystemCursor` (cursor passes behind green lines and disappears behind opaque dead zones).
  - **macOS**: Borderless transparent `NSWindow` at `NSScreenSaverWindowLevel` with `ignoresMouseEvents = YES` across all Spaces and fullscreen apps.
- **Subtle Hardware Flicker:** Pre-rendered glitch variants pulse intermittently every 2.8 to 9.5 seconds with ~0% idle CPU.
- **System Tray / Menu Bar + Persistent `settings.ini` + Autostart**.

---

## Quick Start

### Linux (Wayland & X11)

Install build dependencies:

```bash
# Arch / EndeavourOS
sudo pacman -S base-devel pkgconf gtk3 gtk-layer-shell wayland libx11 libxrandr libayatana-appindicator zlib

# Debian / Ubuntu
sudo apt install build-essential pkg-config libgtk-3-dev libgtk-layer-shell-dev libwayland-dev libx11-dev libxrandr-dev libayatana-appindicator3-dev zlib1g-dev

# Fedora
sudo dnf install gcc make pkgconf-pkg-config gtk3-devel gtk-layer-shell-devel wayland-devel libX11-devel libXrandr-devel libayatana-appindicator-gtk3-devel zlib-devel
```

Build and install:

```bash
git clone https://github.com/mhdztr/screencrag.git
cd screencrag
make
./scripts/install.sh   # installs to ~/.local/bin/screencrag
```

Run it:

```bash
screencrag                     # start overlay (or toggle ON/OFF if already running)
screencrag --mode Wrecked      # switch preset live
screencrag --next-mode         # cycle through all 6 presets
screencrag --flicker toggle    # toggle intermittent hardware flicker
screencrag --toggle            # panic-hide / unhide
screencrag --status            # inspect state, mode, target display, and backend
screencrag --stop              # cleanly exit background daemon
```

<details>
<summary><b>Wayland Keybinds (Hyprland / Sway)</b></summary>

Wayland compositors don't let random apps grab global keys, so bind the exact same shortcuts in 3 lines:

**Hyprland** (`~/.config/hypr/hyprland.conf`):
```ini
bind = CTRL ALT SHIFT, B, exec, screencrag --toggle
bind = CTRL ALT SHIFT, M, exec, screencrag --next-mode
bind = CTRL ALT SHIFT, Q, exec, screencrag --stop
```

**Sway** (`~/.config/sway/config`):
```ini
bindsym Control+Mod1+Shift+b exec screencrag --toggle
bindsym Control+Mod1+Shift+m exec screencrag --next-mode
bindsym Control+Mod1+Shift+q exec screencrag --stop
```

*(On X11, `Ctrl + Alt + Shift + B / M / Q` work out of the box automatically.)*

</details>

---

### Windows

Zero third-party dependencies. Compiles directly with Windows' built-in `.NET Framework 4.x` `csc.exe`:

```powershell
git clone https://github.com/mhdztr/screencrag.git
cd screencrag
powershell -ExecutionPolicy Bypass -File .\build.ps1
.\ScreenCrag.exe
```

Helper batch scripts live in [`windows/`](windows/): `toggle.bat`, `stop.bat`, and `uninstall.bat`.

---

### macOS

Zero third-party dependencies. Requires only Xcode Command Line Tools (`xcode-select --install`):

```bash
git clone https://github.com/mhdztr/screencrag.git
cd screencrag
make
./scripts/install.sh
screencrag
```

Global hotkeys (`Ctrl + Option + Shift + B / M / Q`) and the menu bar status icon work out of the box without Accessibility permissions.

---

## Controls & Shortcuts

| Action | Windows / Linux X11 | macOS | CLI / IPC (Linux & macOS) |
| :--- | :--- | :--- | :--- |
| **Toggle ON / OFF** | `Ctrl + Alt + Shift + B` | `Ctrl + Opt + Shift + B` | `screencrag --toggle` |
| **Cycle Preset** | `Ctrl + Alt + Shift + M` | `Ctrl + Opt + Shift + M` | `screencrag --next-mode` |
| **Quit** | `Ctrl + Alt + Shift + Q` | `Ctrl + Opt + Shift + Q` | `screencrag --stop` |
| **Set Specific Preset** | Tray menu | Menu bar | `screencrag --mode Purple` |
| **Export 1080p Preview** | `ScreenCrag.exe --preview out.png Wrecked` | `screencrag --preview out.png Wrecked` | `screencrag --preview out.png Wrecked` |

---

## Architecture

```text
screencrag/
├── core/
│   ├── damage_renderer.c/.h   # Shared C99 renderer (.NET Random + FBM + COF seams + 6 presets)
│   ├── png_writer.c           # Lightweight zlib PNG exporter for --preview & tray icons
│   └── settings.c/.h          # Cross-platform settings.ini persistence
├── linux/
│   ├── main.c                 # GTK3 + gtk-layer-shell (Wayland) + X11 RandR/hotkeys + tray + IPC
│   └── Makefile
├── macos/
│   ├── main.m                 # Cocoa NSWindow + CGDisplayIsBuiltin + NSStatusItem + Carbon hotkeys
│   └── Makefile
├── windows/
│   ├── src/Program.cs         # Win32 layered window + QueryDisplayConfig + MagShowSystemCursor
│   ├── app.manifest           # PerMonitorV2 DPI awareness
│   └── build.ps1              # Zero-dependency csc.exe build
└── scripts/
    ├── build.sh / install.sh / uninstall.sh
```

---

## Disclaimer

No displays were harmed in the making of this repository. Please do not use ScreenCrag to file fraudulent warranty claims, traumatize IT support for more than 45 seconds, or convince your mom you need an RTX 5090 laptop for "Google Docs."

MIT Licensed. See [LICENSE](LICENSE).
