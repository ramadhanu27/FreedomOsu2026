<div align="center">

# Freedom (FreedomOsu2026)

**Internal osu! mod for osu!stable (Legacy x86) & osu!lazer (x64)** — realtime difficulty changer, humanized pen-tablet/mouse aimbot with replay motion recorder, humanized relax with accuracy control, PP counter, and more.

> Continued from [Ciremun/freedom](https://github.com/Ciremun/freedom).

🌐 **Language / Bahasa:** **English** | [Bahasa Indonesia](README.id.md)

![Platform](https://img.shields.io/badge/Windows_8.1+-0078D6?style=for-the-badge&logo=windows&logoColor=white)
![Mode](https://img.shields.io/badge/Mode%20--%20osu!-E3619B?style=for-the-badge&logo=osu&logoColor=white)
![Clients](https://img.shields.io/badge/Clients-osu!stable%20%26%20osu!lazer-8A2BE2?style=for-the-badge)
![Lazer](https://img.shields.io/badge/osu!lazer-2026.1223.1.0_Dynamic_IL-success?style=for-the-badge)

> [!WARNING]  
> Status: FreedomOsu2026. Use at your own risk — this tool modifies game memory and input behavior at runtime.

</div>

---

## What's New

- **Dynamic IL Patching for osu!lazer (`2026.1223.1.0`):** Fixed the ECMA-335 `METADATA_HEADER` crash (`0xc0000005`) in `sharp.cpp` (proper aligned `stream_count`, x64 masking, and bounds checks). Aimbot, Relax, Difficulty, Timewarp, and Replay Recorder now resolve all metadata tokens, `local_sig`, original IL, and EH tables **dynamically at runtime** instead of relying on hardcoded tokens.
- **Replay Motion Recorder & Style Mimic:** Automatically records cursor paths while watching replays (or optional autoplay) into `freedom_replays/` as `.frec` (and optional `.csv`) named `<Artist - Title [Difficulty]> +<Mods> - <Player> (<YYYYMMDD_HHMMSS>)`, with **Style Mimic** (blend %) and **Follow Recorded Path** auto-matching.
- **DT / NoMod / HT Aimbot Parity:** Reads the live gameplay clock rate in osu!lazer (`MasterGameplayClockContainer` → `get_Rate`) so Double Time (`1.50x`), NoMod (`1.00x`), and Half Time (`0.75x`) share the same smooth, continuous motion curve with speed-based overshoot and $C^1$ momentum decay.
- **Upgraded Idle Bot & Slow-Map Fixes:** Replaces template break paths with natural multi-pattern intro/break/outro movement (`idle_bot.h`), eliminates jumps on slow maps, and cleanly pauses/releases cursor during pause & resume overlays.
- **Auto-Hide Menu & Lazer Hotkey Fix:** Added **Auto-Hide Menu During Gameplay** (returns automatically on pause/menu). osu!lazer now uses **`F7` / `Insert`** to hide/show the menu without conflicting with Fullscreen (`F11`).
- **One-Click Build Script (`build.bat`):** Interactive menu and CLI wrapper that auto-detects Visual Studio Build Tools, compiles `nob.exe` if missing, and builds x64 (`lazer`) / x86 (`legacy`) in isolated environments.

---

## Usage

1. Launch **osu!** (`osu!.exe`).
2. Run your preferred injector or the built-in injector (`injector-legacy.exe` for osu!stable or `injector-lazer.exe` for osu!lazer).
3. The mod UI appears in the top-left corner of the osu! window. Settings are saved automatically to `config.ini` / `imgui.ini`.

### Controls

| Keys / Input | Client | Description |
| :---: | :---: | :--- |
| **Right Click** | Both | Expand / collapse tab settings |
| **F7** / **Insert** | osu!lazer | Toggle / hide the Mod Menu (avoids `F11` Fullscreen conflict) |
| **F11** | osu!stable (Legacy) | Toggle / hide the Mod Menu |
| **Auto-Hide In-Game** | Both | Automatically hides the bar & menu during active gameplay |

---

## Features

- **Difficulty Changer:**
  * Approach Rate (`AR`), Circle Size (`CS`), Overall Difficulty (`OD`), and Drain Rate (`DR` on osu!lazer) with lock toggles
- **Humanized Aimbot (osu!stable & osu!lazer):**
  * **Device & Grip Profiles:** Pen Tablet (`Hover` / `Drag`) or Mouse, `Wrist Aim` / `Arm Aim` joint-pivot curvature, and `Right-Handed` / `Left-Handed` orientation
  * **Natural Kinematics & Tempo Parity:** Time-based $C^1$ Cubic Hermite curves, Catmull-Rom continuous stream flow, consistent DT/NoMod/HT velocity continuity, Edge Hits, speed-based Overshoot & bounce recovery, and micro-tremor
  * **Spinner & Spin Radius:** Tangential spiral capture into configurable `Spin Radius` (`14..65`), `Spins Per Minute`, and `CW`/`CCW` direction without instant teleportation
  * **Idle Bot / Wander:** Multi-pattern natural intro, break, and post-spinner outro movement (`Adaptive`, `Always Move`, `Mostly Rest`) with `Wander Speed` and `Rest Chance`
  * **Pause & Resume Safety:** Automatically stops overriding and releases cursor input when paused or when the resume overlay is active (osu!lazer)
- **Replay Motion Recorder & Mimic (osu!stable & osu!lazer):**
  * **Auto-Record Replays:** Captures cursor movement when watching replays (and optionally Autoplay) into `freedom_replays/` (`.frec` + optional `.csv`, git-ignored)
  * **Descriptive Filenames:** Includes artist, title, difficulty, active mods, player name, and timestamp
  * **Replay Style Mimic:** Blends recorded arc strength, overshoot, pace, tremor, and device/grip style into live aimbot (`Blend %`)
  * **Follow Recorded Path:** Auto-loads matching beatmap recordings with adjustable `Time Offset (ms)`
- **Humanized Relax (osu!stable & osu!lazer):**
  * `SingleTap` & `Alternate` styles with `Humanize Alternate` (SingleTap mix) & `Auto-Alt Streams`
  * Variable Timing Spread (~UR), Timing Offset (`±20 ms`), `Key Hold` duration, `Nerve Timing Drift`, `Check Cursor Position`, `Auto-Hold Sliders & Spinners`, and `Simulate Key Overlay` (Lazer)
  * **Humanize Accuracy (`300 / 100 / 50 / Miss`):** Separate percentage sliders for **100 (Ok)**, **50 (Meh)**, and **Miss** using beatmap OD windows (supports `HR`/`EZ`), **Error Direction** (`Natural Mix`, `Early`, `Late`), live estimated accuracy readout, and anti-Notelock cooldown
- **PP Counter Overlay (osu!stable):**
  * Lightweight movable/resizable HUD with theme, opacity, map stats, acc/UR, hit counts, or compact PP-only mode
- **Timewarp & Mods:**
  * Timewarp playback rate multiplier
  * Score Multiplier, Unmod Flashlight, Unmod Hidden (osu!stable)
  * Replay Copy (`HR`, Replay Keys/Aim only, Leaderboard replay download on osu!stable)
- **Misc:**
  * Auto-hide menu during gameplay, adjustable UI font size, and custom Discord RPC status text

---

## Build

### Requirements

* Visual Studio / MSVC Build Tools (`x64` for osu!lazer, `x86` for osu!stable)
* Windows SDK
* .NET Framework SDK (for osu!stable CLR module)

### Option 1: Using `build.bat` (Recommended)

Double-click **`build.bat`** to open the interactive menu, or run it from Command Prompt:

```bat
build.bat lazer       :: Build freedom-lazer.dll (x64) + injector-lazer.exe
build.bat legacy      :: Build freedom-legacy.dll (x86) + injector-legacy.exe
build.bat all         :: Build both sequentially (lazer then legacy)
build.bat lazer-run   :: Build osu!lazer and launch injector
build.bat clean       :: Remove temporary *.obj files
```

Optional flags: `debug`, `rebuild`, `console` (e.g. `build.bat lazer debug console`).

### Option 2: Manual (`nob.exe`)

First bootstrap `nob.exe` from a Developer Command Prompt:

```bat
cl.exe nob.c
```

**Build osu!lazer (x64 — run inside `vcvars64.bat`):**

```bat
nob.exe -lazer
```

Produces `freedom-lazer.dll` and `injector-lazer.exe`.

**Build osu!stable / Legacy (x86 — run inside `vcvars32.bat`):**

```bat
nob.exe -legacy
```

Produces `freedom-legacy.dll` and `injector-legacy.exe`.

> [!NOTE]
> Build `-lazer` and `-legacy` sequentially (do not run them simultaneously), as the `-legacy` target cleans shared `*.obj` files before compiling `x86` objects.

To see all build flags:

```bat
nob.exe -help
```

---

## Acknowledgements

* [Ciremun/freedom](https://github.com/Ciremun/freedom)
* [Dear ImGui](https://github.com/ocornut/imgui)
* [MinHook](https://github.com/TsudaKageyu/minhook)
* [stb](https://github.com/nothings/stb)
* [nob.h](https://github.com/tsoding/nob.h)
* [pattern.h](https://github.com/Ciremun/freedom/blob/6c0ebbc374dc34ff8925b1758d01ed5911e9fc47/vendor/pattern.h)
