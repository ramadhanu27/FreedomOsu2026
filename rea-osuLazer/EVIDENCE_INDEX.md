# REA Evidence Index

## Files Analyzed

| Path | SHA-256 | Format | Architecture | Managed? |
|------|---------|--------|--------------|----------|
| C:\Users\User\AppData\Local\osulazer\current\osu!.exe | df0a9b72305e54ede1c396aee18ceae61796023817a981c8b93ed52ceb696ee5 | PE32+ | x86_64 | No (native launcher) |
| C:\Users\User\AppData\Local\osulazer\current\osu!.dll | a0119b62a901b670f2fb3e5d109de96b5ecb42d9b001d4bb29e7813554352293 | PE32+ | x86_64 | Yes (.NET 10, IL-only) |
| C:\Users\User\AppData\Local\osulazer\current\osu.Game.dll | 6fe2dc1e275782823d0da8770abe40b2db59f3ce9c330dbad3afe4ab38ee3771 | PE32 | x86 | Yes (.NET 10, IL-only) |
| C:\Users\User\AppData\Local\osulazer\current\osu.Game.Auth.dll | 8e1807de5e0fd05160c5bc2ca82422bac1fe320aa644df8093e7cb30c5fbfe2f | PE32 | x86 | Yes (.NET 10, IL-only) |

## REA Evidence IDs

| Evidence ID | Tool | Target | Summary |
|---|---|---|---|
| ev_df0a9b72... | inspect_managed_artifact | osu!.exe | Native PE, no CLI directory |
| ev_297d366f... | inspect_managed_artifact | osu!.dll | Managed, 86 types, 364 methods |
| ev_c2385ef8... | inspect_managed_artifact | osu.Game.dll | Managed, 7,539 types, 52,826 methods |
| ev_c3a2bda4... | inspect_managed_artifact | osu.Game.Auth.dll | Managed, 217 types, 1,581 methods |
| ev_15e15688... | inspect_managed_members | osu.Game.Auth.dll — osu.Game.Auth.Loader | Obfuscated loader, 3 fields, 3 methods |
| ev_9da9ffcc... | inspect_managed_members | osu.Game.Auth.dll — types m, \u000f\u0005\u0018 | Obfuscated types, 362+ methods |
| ev_a456f66b... | inspect_managed_members | osu.Game.dll — OsuGameBase, Replay, APIAccess | Core game types |
| ev_0fd4a9cf... | inspect_managed_members | osu.Game.dll — Score, MultiplayerClient | Score and multiplayer types |
| ev_eca52e9b... | inspect_file_strings | osu.Game.dll | UTF-8 strings (29,894 total) |
| ev_e79092ef... | inspect_file_strings | osu.Game.dll | Long strings min-20 (13,439 total) |

## Key Type Findings

### Obfuscated Types (osu.Game.Auth.dll)

Type `\u000f\u0005\u0018` (3-character obfuscated name):
- Fields: `\u0002\u0005\u0018` (class \u000e\u0017), `\b\u0005\u0018` (System.IO.Stream), `a1` (valuetype \u000f\u0005\u0018/a1)

Type `m` (top-level single-letter, 362 methods, 40 fields):
- Fields include: `System.Type[]`, `Stack`1<m/\u0005>`, `Dictionary`2<MethodBase, int>`, `Dictionary`2<m/\u0006, m/\u000f>`, multiple `System.Type` references
- Contains user strings: `"98a0e4014ec74189651ca0b07c10b130"`, `"A:/lUH$F[_"`

### Anti-Cheat-Relevant Types (osu.Game.dll)

- `osu.Game.OsuGameBase` — main game class, has `VersionHash` string field
- `osu.Game.Replays.Replay` — replay data container
- `osu.Game.Online.API.APIAccess` — API access with liveness probe and failure counting
- `osu.Game.Scoring.Score` — score with Replay reference
- `osu.Game.Online.Multiplayer.MultiplayerClient` — multiplayer client (197 methods)

## Analysis Method

All analysis performed using REA managed static analysis provider (rea-dotnet-static). No target code was executed; all findings are from static metadata/CIL inspection.
