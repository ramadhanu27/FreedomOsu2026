# osu!lazer Anti-Cheat REA Analysis Report

**Target:** `C:\Users\User\AppData\Local\osulazer\current\`
**Analysis date:** 2026-12-25
**Output folder:** `C:\Users\User\Desktop\Latihan\FreedomOsu2026\rea-osuLazer/`

---

## 1. Target Overview

osu!lazer is a .NET 10 client application. Key assemblies in the target directory:

| File | Size | Type | Role |
|------|------|------|------|
| `osu!.exe` | 256,288 | Native PE (x64) | Launcher (no CLI, not managed) |
| `osu!.dll` | 252,192 | Managed PE (x64, IL-only) | Bootstrapper / entry point |
| `osu.Game.dll` | 7,240,480 | Managed PE (x86, IL-only) | Core game logic (7,539 types, 52,826 methods) |
| `osu.Game.Auth.dll` | 244,512 | Managed PE (x86, IL-only) | Authentication + obfuscated loader |
| `osu.Framework.dll` | 3,982,112 | Managed PE (x86, IL-only) | Game framework |

**Entry point chain:** `osu!.exe` → `osu.Desktop.Program.Main` (in `osu!.dll`) → creates `osu.Desktop.OsuGameDesktop` → instantiates `osu.Game.Auth.Loader` → `Loader.Run()`.

---

## 2. Anti-Cheat Findings

### 2.1 Code Obfuscation in osu.Game.Auth.dll (Evidence: ev_15e15688..., ev_9da9ffcc...)

`osu.Game.Auth.dll` contains **heavily obfuscated types**, indicating a code protection layer (consistent with ConfuserEx-style obfuscation) used to protect anti-cheat and integrity-check logic.

**Obfuscated types identified:**

| Type full_name | Methods | Fields | Notes |
|---|---|---|---|
| `\u000f\u0005\u0018` (3-char name) | 4 | 3 | Obfuscated helper type |
| `m` (nested, inside another type) | 0 | 6 | Obfuscated nested struct/class |
| `m` (top-level, single-letter name) | **362** | **40** | Large obfuscated class with method dictionaries |

**Type `m` (top-level) key fields:**
- `System.Type[]` — array of types (likely for reflection-based dispatch)
- `System.Collections.Generic.Stack`1<m/\u0005>` — stack-based control flow obfuscation
- `System.Collections.Generic.Dictionary`2<System.Reflection.MethodBase, System.Int32>` — **method-to-index mapping**, used for method instrumentation or indirect calls
- `System.Collections.Generic.Dictionary`2<m/\u0006, m/\u000f>` — nested type dictionary

**Obfuscated string literals in `osu.Game.Auth.Loader`:**
- `"GC4mhH$F[]"` (offset 0x70000161) — loaded in method `\u0006` (token 0x060005c2)
- `"'RYCZH$F[]"` (offset 0x70000177) — loaded in method `Dispose` (token 0x060005c3)

These appear to be XOR-encrypted or otherwise encoded strings, decrypted at runtime by the obfuscated helper types.

**Assessment:** This obfuscation layer protects client-side integrity checks and anti-cheat logic from static analysis and tampering.

---

### 2.2 osu.Game.Auth.Loader (Evidence: ev_15e15688eddc653552d9119ac8f13a0a0afcae38fa1df38f173daa87c66f40a0)

`osu.Game.Auth.Loader` is instantiated by `osu.Desktop.Program.Main` (token 0x0a000102 → `.ctor`, token 0x0a000101 → `Run`).

**Methods:**
- `.ctor` (0x060005c1) — stores `GameHost` and `OsuGameBase` references, calls obfuscated method `\u0006`
- `\u0006` (0x060005c2) — creates an array, calls obfuscated methods on types `\u000f\u0005\u0018` and `m`, loads string `"GC4mhH$F[]"`
- `Dispose` (0x060005c3) — similar pattern, loads string `"'RYCZH$F[]"`

The Loader calls into obfuscated types during initialization and disposal, suggesting it performs integrity/authentication checks at startup and shutdown.

---

### 2.3 osu.Game.Online.API.APIAccess (Evidence: ev_a456f66b...)

`osu.Game.Online.API.APIAccess` is the online API communication layer (55 methods, 23 fields). Relevant anti-cheat-adjacent members:

**Fields:**
- `failureCount` — counts API failures (potential rate-limit / abuse detection)
- `livenessStopwatch` — **liveness probe timer** for detecting client responsiveness
- `state` — API connection state
- `localUserState` — local user session state

**User strings (relevant):**
- `"APIAccess is in a failing state, waiting a bit before we try again..."`
- `"Liveness probe failed: "`
- `"Login failed for username "`
- `"API failure count is now "`
- `"User not logged in"`
- `"Login no longer valid"`

**Assessment:** The liveness probe and failure counting are client-side mechanisms that feed into server-side anti-cheat. Unresponsive or malfunctioning clients are flagged.

---

### 2.4 osu.Game.OsuGameBase (Evidence: ev_a456f66b...)

The main game base class (98 methods, 52 fields). Key anti-cheat-relevant field:

- **`<VersionHash>k__BackingField`** (`string`) — version integrity hash, likely compared against server expectations to detect modified clients.

Other relevant fields:
- `<API>k__BackingField` (`IAPIProvider`) — online API access
- `<Storage>k__BackingField` (`Storage`) — local file storage access
- `<BeatmapManager>k__BackingField`, `<ScoreManager>k__BackingField` — content/score managers

---

### 2.5 osu.Game.Scoring.Score and osu.Game.Replays.Replay (Evidence: ev_0fd4a9cf...)

**`osu.Game.Scoring.Score`** (2 methods, 2 fields):
- `ScoreInfo` — score metadata
- `Replay` (`osu.Game.Replays.Replay`) — attached replay data

**`osu.Game.Replays.Replay`** (2 methods, 2 fields): replay frame container.

**Assessment:** Score objects carry replay data, enabling server-side replay validation — a core anti-cheat mechanism in osu! where submitted scores are validated against recorded input replay data.

---

### 2.6 osu.Game.Online.Multiplayer.MultiplayerClient (Evidence: ev_0fd4a9cf...)

Multiplayer client (197 methods, 48 fields) implements online play interfaces:
- `IMultiplayerClient`, `IMatchmakingClient`, `IRankedPlayClient`, `IStatefulUserHubClient`

Fields include connection state, pending requests, cards with playlist items, gameplay abort reasons. Multiplayer matches are server-authoritative, limiting client-side cheating.

---

## 3. Anti-Cheat Architecture Summary

| Layer | Component | Mechanism |
|-------|-----------|-----------|
| **Code protection** | `osu.Game.Auth.dll` obfuscated types (`m`, `\u000f\u0005\u0018`) | Control-flow obfuscation, method dictionaries, encrypted strings |
| **Loader integrity** | `osu.Game.Auth.Loader` | Obfuscated startup/shutdown checks with encrypted strings |
| **Version integrity** | `osu.Game.OsuGameBase.VersionHash` | Client version hash compared server-side |
| **Online validation** | `osu.Game.Online.API.APIAccess` | Liveness probes, failure counting, auth state |
| **Replay validation** | `osu.Game.Scoring.Score` + `osu.Game.Replays.Replay` | Scores submitted with replay data for server verification |
| **Multiplayer** | `osu.Game.Online.Multiplayer.MultiplayerClient` | Server-authoritative match state |

---

## 4. Evidence Index

All evidence is retained in the REA session. Key evidence IDs:

| Evidence ID | Description |
|---|---|
| `ev_df0a9b72...` | `osu!.exe` — native PE launcher (not managed) |
| `ev_297d366f...` | `osu!.dll` — managed bootstrapper, `osu.Desktop.Program.Main` entry point |
| `ev_c2385ef8...` | `osu.Game.dll` — core game assembly (7,539 types, 52,826 methods) |
| `ev_c3a2bda4...` | `osu.Game.Auth.dll` — auth + obfuscated loader |
| `ev_15e15688...` | `osu.Game.Auth.Loader` — obfuscated auth loader |
| `ev_9da9ffcc...` | `osu.Game.Auth.dll` obfuscated types `m`, `\u000f\u0005\u0018` |
| `ev_a456f66b...` | `osu.Game.dll` — `osu.Game.OsuGameBase`, `osu.Game.Replays.Replay`, `osu.Game.Online.API.APIAccess` |
| `ev_0fd4a9cf...` | `osu.Game.dll` — `osu.Game.Scoring.Score`, `osu.Game.Online.Multiplayer.MultiplayerClient` |
| `ev_eca52e9b...` | `osu.Game.dll` UTF-8 strings (29,894 strings) |
| `ev_e79092ef...` | `osu.Game.dll` long strings (min 20 chars, 13,439 strings) |

---

## 5. Conclusions

1. **osu!lazer relies primarily on server-side anti-cheat** — replay validation, API liveness probes, and version integrity checks are the main mechanisms.

2. **Client-side code is obfuscated** — `osu.Game.Auth.dll` contains heavily obfuscated types with single-character names, method-to-index dictionaries, stack-based control flow, and encrypted string literals. This protects integrity-check logic from tampering.

3. **The Loader performs obfuscated startup checks** — `osu.Game.Auth.Loader` calls into obfuscated helper types during initialization, likely performing client integrity verification.

4. **No dedicated `AntiCheat` namespace exists** — anti-cheat functionality is distributed across `osu.Game.Auth`, `osu.Game.Online.API`, `osu.Game.Scoring`, and `osu.Game.OsuGameBase` rather than a single anti-cheat module.

5. **Replay data is bundled with scores** — `osu.Game.Scoring.Score` contains a `Replay` field, enabling server-side replay validation of submitted scores.
