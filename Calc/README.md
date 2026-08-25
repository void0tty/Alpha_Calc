<div align="center">

# Cardputer ADV — Calculus Calculator

**Dedicated firmware for the M5Stack Cardputer ADV.**
A pocket calculus calculator with a real textbook-style 2D input editor and
Wolfram|Alpha–powered results, graphs and step-by-step solutions.

[![Version](https://img.shields.io/badge/version-1.0.0-blue.svg)](https://github.com/YOUR_USERNAME/YOUR_REPO/releases/tag/v1.0.0)
[![Platform](https://img.shields.io/badge/platform-ESP32--S3-orange.svg)](https://www.espressif.com/en/products/socs/esp32-s3)
[![Framework](https://img.shields.io/badge/framework-Arduino%20%2F%20PlatformIO-00979D.svg)](https://platformio.org/)
[![Hardware](https://img.shields.io/badge/hardware-M5Stack%20Cardputer%20ADV-lightgrey.svg)](https://docs.m5stack.com/)
[![License](https://img.shields.io/badge/license-MIT-green.svg)](LICENSE)

</div>

---

## Table of Contents

- [Overview](#overview)
- [Features](#features)
- [Hardware](#hardware)
- [Project Structure](#project-structure)
- [Getting Started](#getting-started)
  - [Prerequisites](#prerequisites)
  - [Clone the Repository](#clone-the-repository)
  - [Build & Flash](#build--flash)
- [First Boot & SD Card](#first-boot--sd-card)
- [Wolfram AppID Setup (free)](#wolfram-appid-setup-free)
- [Keyboard Reference](#keyboard-reference)
- [Natural Input Mode](#natural-input-mode)
- [Configuration Files](#configuration-files)
- [Themes](#themes)
- [Troubleshooting](#troubleshooting)
- [Design Notes](#design-notes)
- [Roadmap](#roadmap)
- [Contributing](#contributing)
- [License](#license)
- [Acknowledgments](#acknowledgments)

---

## Overview

This project turns an **M5Stack Cardputer ADV** into a dedicated calculus
calculator, closer in spirit to a Casio/TI graphing calculator than to a
general-purpose gadget. The home screen is *only* an input line and a
battery icon — no launcher, no app drawer.

Input is built as a real **expression tree** (not a linear string), so
fractions, powers, roots and integrals render as an actual textbook layout
while you type. Solving is delegated to **Wolfram|Alpha**, using only the
free-tier APIs:

- **Simple API** (`/v1/simple`) — returns the full result page pre-rendered
  as a GIF (including any plot), which the firmware decodes on-device and
  lets you scroll/pan through.
- **Short Answers API** (`/v1/result`) — a compact one-line answer shown in
  the header and saved to history.

> This firmware does **not** use the paid Full Results JSON API.

## Features

- 📝 Textbook-style editor — fractions, powers, `n`‑th roots, `sin`/`cos`/`tan`,
  `ln`/`log`, `d/dx`, indefinite `∫`, definite `∫`
- 🖥️ Minimal, calculator-first home screen (input + battery only)
- 🌐 Wolfram **Simple API** results rendered as an on-device, scrollable GIF
- ⚡ Wolfram **Short Answers API** for instant one-line results
- 📶 Built-in Wi-Fi manager (scan, save, connect)
- 🔊 Sound manager — key clicks, solve chime, adjustable volume
- 🕘 Query history, saved to SD card
- 🎨 Four display themes — Light, Dark, Classic amber‑LCD, Slate
- 🔤 Large 12×16 textbook glyphs, legible at arm's length
- ⌨️ Full "Natural input" free-text mode for arbitrary Wolfram queries
- 💾 Self-healing SD config — regenerates `/config.txt` if missing/corrupt
- 🔋 Power manager with auto-dim and auto-sleep
- 🧠 Automatic recovery from the Cardputer ADV's "PSRAM 0 KB" launcher quirk

## Hardware

| Requirement | Details |
|---|---|
| Board | **M5Stack Cardputer ADV** (Stamp‑S3A, ESP32‑S3FN8) |
| Display | 240×135 built-in LCD |
| Storage | microSD card, **FAT32** formatted |
| Connectivity | Wi-Fi (2.4 GHz) for Wolfram|Alpha requests |
| Note | This chip has **no PSRAM** — the firmware is tuned for that (see [Troubleshooting](#troubleshooting)) |

## Project Structure

```text
Calc/
├── include/                  # Public headers
│   ├── App.h                 # Main app state/screen interface
│   ├── AppConfig.h           # Firmware constants, version, paths, defaults
│   ├── Expr.h                # Expression tree node types
│   ├── ExprEditor.h          # Textbook editor (cursor, insert, navigate)
│   ├── ExprRender.h          # Expression tree -> pixels renderer
│   ├── GifView.h             # GIF decode + scrollable viewer
│   ├── Theme.h                # Color palettes for the 4 themes
│   └── WolframClient.h       # Wolfram|Alpha API client
│
├── src/
│   ├── App.cpp               # Screens, input handling, UI flow
│   ├── main.cpp              # Arduino entry point (setup/loop)
│   │
│   ├── engine/
│   │   ├── GifView.cpp        # AnimatedGIF decode -> RGB565 in RAM, scroll blit
│   │   └── WolframClient.cpp  # HTTP calls to /v1/simple and /v1/result
│   │
│   ├── managers/
│   │   ├── ConfigManager.{h,cpp}   # /config.txt read/write, defaults, repair
│   │   ├── HistoryManager.{h,cpp}  # /history.json read/write
│   │   ├── PowerManager.{h,cpp}    # Auto-dim, auto-sleep, restart handling
│   │   ├── SoundManager.{h,cpp}    # Key clicks, solve chime, volume
│   │   └── WiFiManager.{h,cpp}     # Scan, connect, saved-network storage
│   │
│   └── math/
│       ├── Expr.cpp           # Expression tree construction/serialization
│       ├── ExprEditor.cpp     # Cursor movement, insertion, hole navigation
│       └── ExprRender.cpp     # Recursive textbook layout + drawing
│
├── .vscode/                  # Editor configuration (IntelliSense, launch)
├── platformio.ini            # Board, framework, and library dependencies
├── .gitignore
├── LICENSE
└── README.md
```

## Getting Started

### Prerequisites

- [PlatformIO](https://platformio.org/) — either the standalone CLI or the
  [VS Code](https://platformio.org/platformio-ide) / Cursor extension
- A USB-C cable
- An M5Stack Cardputer ADV
- A FAT32-formatted microSD card (recommended, not strictly required to boot)
- A free [Wolfram|Alpha AppID](https://developer.wolframalpha.com)

### Clone the Repository

```bash
git clone https://github.com/YOUR_USERNAME/YOUR_REPO.git
cd YOUR_REPO
```

### Build & Flash

From inside the project folder (where `platformio.ini` lives):

```bash
# Build only
pio run

# Build and flash over USB
pio run -t upload

# Open the serial monitor after flashing
pio device monitor
```

Or, in VS Code with the PlatformIO extension: open the folder, then use the
PlatformIO toolbar (✓ Build, → Upload, 🔌 Monitor).

> If USB serial stays silent after flashing, the firmware is still running —
> the Cardputer ADV uses USB-CDC, and some terminals need a re-open after
> reset to pick the port back up.

## First Boot & SD Card

With a FAT32 microSD card inserted, the firmware writes/reads:

| File | Purpose |
|---|---|
| `/config.txt` | Theme, sound, brightness, **Wolfram AppID** |
| `/wifi_saved.json` | Known Wi-Fi networks |
| `/history.json` | Recent queries |
| `/graphs/last.gif` | Last Simple API result image |

If `/config.txt` is missing or corrupted, it is regenerated automatically —
this will not crash the firmware.

## Wolfram AppID Setup (free)

1. Create a free AppID at [developer.wolframalpha.com](https://developer.wolframalpha.com)
2. On the device, press **G0** (or the `` ` `` key) → **Wolfram API key** →
   type/paste it → **Enter**
3. Go to **Settings → Wi‑Fi → Scan** → select your network → enter the
   password → **Enter**

Both the Simple API and Short Answers API work on the free AppID tier (rate
limits apply). Step-by-step solutions are a Wolfram|Alpha **Pro** feature on
their server; the firmware always requests them
(`podstate=Result__Step-by-step solution`), so they appear automatically the
moment the linked AppID has Pro — no firmware update required. On a free
AppID you still get full pods, the short answer, and any plot, just not the
worked steps.

## Keyboard Reference

The physical keycaps already print arrow icons on `;` `,` `.` `/` — this
firmware uses exactly that legend, held with **fn**:

| Key | Action |
|---|---|
| digits / letters | number or variable |
| `/` `^` `(` | fraction, power, parentheses (no `fn` needed) |
| `fn` + `,` `;` `.` `/` | move left / up / down / right in the expression |
| `TAB` / `fn+TAB` | next / previous empty hole |
| `fn+N` | toggle Natural (free-text) input mode |
| `Enter` | solve (Simple API) |
| `fn+Enter` | plot the expression |
| `DEL` / `fn+DEL` | backspace / clear all |
| `` ` `` or **G0** button | settings / back |

**fn templates:** `Q` √, `R` ⁿ√, `F` fraction, `S`/`C`/`T` sin/cos/tan,
`L` ln, `G` log, `A` abs, `D` d/dx, `I` integral, `O` definite integral,
`P` π, `E` *e*, `8` ∞.

## Natural Input Mode

`fn+N` swaps the textbook editor for a plain text box. Every key types a
literal character — giving you full keyboard access, any variable name (not
just single letters), multiple equations/expressions separated by `,` or
`;`, or a plain-English question. The text is sent to Wolfram|Alpha exactly
as typed, using its own free-form parser, instead of being built from the
textbook editor's templates.

- `fn+,` / `fn+/` — move the cursor left / right within the text
- `fn+;` / `fn+.` — scroll up / down through wrapped lines
- The mode choice (textbook vs. natural) is remembered across restarts
- `fn+N` again switches back to the textbook editor at any time

Bare `,` `;` `'` `.` are unused by the math grammar, so reserving `fn+` on
them for navigation costs nothing — decimal points still work with a bare
`.`, fractions still work with a bare `/`.

## Configuration Files

All state lives on the microSD card as plain text/JSON, so it's easy to
inspect or reset by hand:

- **`/config.txt`** — theme index, sound on/off, volume, brightness,
  Wolfram AppID
- **`/wifi_saved.json`** — array of `{ssid, password}` entries
- **`/history.json`** — array of recent `{query, shortAnswer}` entries,
  capped at the most recent 24
- **`/graphs/last.gif`** / **`/graphs/last.raw`** — cached last result image

Deleting any of these is safe; the firmware regenerates sane defaults on
next boot.

## Themes

Cycle through four built-in display themes from **Settings → Theme**:

| Theme | Style |
|---|---|
| Light | Clean, high-contrast light UI |
| Dark | Low-glare dark UI |
| Classic | Amber-on-black LCD, calculator-nostalgia look |
| Slate | Premium muted palette *(default)* |

## Troubleshooting

**A big SD card doesn't fix "out of memory."** Graphs and steps are decoded
into the ESP32's RAM, not the SD card — the card only stores config, history
and a cached copy of the last image. If the About screen shows
`PSRAM NOT FOUND` (or free PSRAM near 0), see below — that's expected on
this specific board, not a bug.

**This board has no PSRAM at all.** The Cardputer ADV's chip (Stamp‑S3A /
ESP32‑S3FN8) has ~320 KB of internal SRAM only, shared with Wi‑Fi/BT and the
UI. The firmware's GIF download and decode buffers are deliberately sized
down (`MAX_GIF_BYTES_NOPSRAM`, `MAX_GIF_H_NOPSRAM` in `AppConfig.h`) to fit
inside that budget rather than assuming PSRAM exists.

**Booting through an app launcher shows `PSRAM: 0 KB free`.** Some launchers
jump straight into a loaded `.bin`'s entry point instead of doing a real
chip reset. Since PSRAM is mapped very early in the boot ROM/bootloader
sequence — before that jump happens — the launched app never sees it. Two
ways to recover:

1. The firmware detects this itself and performs **one automatic real
   restart** on boot when this condition is seen — this alone fixes it on
   most launchers, since `esp_restart()` re-runs the actual boot sequence.
2. If that isn't enough, use **Settings → Restart device**, or flash
   directly over USB (`pio run -t upload`) instead of through the launcher,
   to confirm the hardware itself is fine.

**Image decode failed / graph didn't load.** Usually a Wi‑Fi hiccup mid
download. The firmware falls back to a smaller request width automatically;
retry the query if it still fails.

## Design Notes

- Input is a real expression tree, not a linear string, so a fraction looks
  like a fraction while you type, not just as a `/`.
- The Simple API image is a GIF; `AnimatedGIF` decodes the first frame into
  RGB565 in RAM, and the result screen blits it with vertical/horizontal
  scroll.
- Solving runs on a FreeRTOS task so the "Computing…" screen can animate
  without blocking input handling.
- The Arduino loop task's default 8 KB stack is raised to 32 KB
  (`getArduinoLoopTaskStackSize`) because the recursive expression
  renderer/editor can otherwise overflow it on long equations.

## Roadmap

Ideas for future versions (contributions welcome):

- [ ] Offline evaluation for simple arithmetic (no Wi‑Fi round trip)
- [ ] Expression history re-edit (recall a past query into the editor)
- [ ] Battery percentage calibration screen
- [ ] Additional themes / custom theme editor

## Contributing

Issues and pull requests are welcome.

1. Fork the repository
2. Create a feature branch: `git checkout -b feature/my-feature`
3. Commit your changes: `git commit -m "Add my feature"`
4. Push to the branch: `git push origin feature/my-feature`
5. Open a Pull Request

Please keep hardware-specific magic numbers documented (see `AppConfig.h`
for the style) — future readers on different boards will thank you.

## License

This project is licensed under the **MIT License** — see [LICENSE](LICENSE)
for details.

## Acknowledgments

- [M5Stack](https://m5stack.com/) — Cardputer ADV hardware and the
  `M5GFX` / `M5Unified` / `M5Cardputer` libraries
- [Wolfram|Alpha](https://www.wolframalpha.com/) — Simple API and Short
  Answers API
- [bitbank2/AnimatedGIF](https://github.com/bitbank2/AnimatedGIF) — on-device
  GIF decoding
- [bblanchon/ArduinoJson](https://github.com/bblanchon/ArduinoJson) — config
  and history serialization

---

<div align="center">

**v1.0.0** — built for the M5Stack Cardputer ADV

</div>
