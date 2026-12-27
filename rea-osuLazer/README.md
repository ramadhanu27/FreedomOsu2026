# REA OSU!Lazer Anti-Cheat Analysis

Target: `C:\Users\User\AppData\Local\osulazer\current\`
Output folder: `C:\Users\User\Desktop\Latihan\FreedomOsu2026\rea-osuLazer/`

This document records findings from REA static analysis of osu!lazer binaries to understand how its anti-cheat works.

## Target Overview

osu!lazer is a .NET (managed) application. Main entry: `osu!.exe` + `osu!.dll`.
Key managed assemblies present:
- `osu!.exe` / `osu!.dll` — entry point / bootstrapper
- `osu.Framework.dll` — game framework
- `osu.Game.dll` (~7 MB) — core game logic (likely contains anti-cheat)
- `osu.Game.Auth.dll` — authentication
- `osu.Game.Resources.dll` — resources (~135 MB)
- Ruleset DLLs: Catch, Mania, Osu, Taiko
- Plus many 3rd party .NET and native DLLs (SDL2/3, Veldrid, FFmpeg, Realm, SQLite, Sentry, etc.)

## Plan

1. Open `osu!.exe` via REA (managed PE) — inspect entry point, references.
2. Open `osu.Game.dll` — search for anti-cheat related strings/types/methods.
3. Dump relevant managed members and report findings here.
