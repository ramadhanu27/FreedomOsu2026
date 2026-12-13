<div align="center">

# Freedom (FreedomOsu2026)

**Internal osu! mod for osu!stable (Legacy x86) & osu!lazer (x64)** — realtime difficulty changer, humanized pen-tablet/mouse aimbot, humanized relax with accuracy control, PP counter, and more.

> Continued from [Ciremun/freedom](https://github.com/Ciremun/freedom).

🌐 **Language / Bahasa:** **English** | [Bahasa Indonesia](README.id.md)

![Platform](https://img.shields.io/badge/Windows_8.1+-0078D6?style=for-the-badge&logo=windows&logoColor=white)
![Mode](https://img.shields.io/badge/Mode%20--%20osu!-E3619B?style=for-the-badge&logo=osu&logoColor=white)
![Clients](https://img.shields.io/badge/Clients-osu!stable%20%26%20osu!lazer-8A2BE2?style=for-the-badge)

> [!WARNING]  
> Status: Unknown. Use at your own risk — this tool modifies game memory and input behavior at runtime.

</div>

---

## Usage

1. Launch **osu!** (`osu!.exe`).
2. Run your preferred injector or the built-in injector (`injector-legacy.exe` for osu!stable or `injector-lazer.exe` for osu!lazer).
3. The mod UI appears in the top-left corner of the osu! window. Settings are saved automatically to `imgui.ini` / config.

### Controls

| Keys / Input | Description |
| :---: | :--- |
| **Right Click** | Expand / collapse tab settings |
| **F11** | Toggle / hide the Mod Menu |

---

## Features

- **Difficulty Changer:**
  * Approach Rate (`AR`), Circle Size (`CS`), Overall Difficulty (`OD`), and Drain Rate (`DR` on osu!lazer) with lock toggles
- **Humanized Aimbot (osu!stable & osu!lazer):**
  * **Device & Grip Profiles:** Pen Tablet (`Hover` / `Drag`) or Mouse, `Wrist Aim` / `Arm Aim` joint-pivot curvature, and `Right-Handed` / `Left-Handed` orientation
  * **Natural Kinematics:** Time-based $C^1$ Cubic Hermite curves, Catmull-Rom continuous stream flow, Edge Hits, Overshoot & bounce recovery, and micro-tremor
  * **Spinner & Spin Radius:** Tangential spiral capture into configurable `Spin Radius` (`14..65`), `Spins Per Minute`, and `CW`/`CCW` direction without instant teleportation
  * **Idle Wander:** Natural break/intro/outro movement (`Adaptive`, `Always Move`, `Mostly Rest`) with `Wander Speed` and `Rest Chance`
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
  * Adjustable UI font size & custom Discord RPC status text

---

## Build

### Requirements

* Visual Studio / MSVC Build Tools (`x64` for osu!lazer, `x86` for osu!stable)
* Windows SDK
* .NET Framework SDK (for osu!stable CLR module)

### Compile Commands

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
