# Merit

Character progression and decoupled leveling SKSE plugin for Skyrim Special Edition (`1.5.97`, `1.6.1170`, `1.7.104`).

## Features

- Single universal DLL (`Merit.dll`) with no `.esp` and no `.swf` overrides.
- Decoupled or hybrid skill-to-character XP (`SkillXPWeight` from `0.0` pure decoupled to `1.0` full vanilla, plus per-skill weights).
- Configurable level curves (`Vanilla`, `Formula`, and `Breakpoints`) with `MaxPlayerLevel` cap and optional percentage preservation when changing curves mid-save.
- Native HUD XP meter animation with burst coalescing, plus console commands (`GetXPForNextLevel`, `AdvancePCLevel`, `AddMeritXP`).
- XP sources for quests and per-objective completion (with SKSE co-save deduplication under UID `MRIT`), map marker discovery, location clearing across all engine clear paths, first-read books, and dynamic combat kills with minion attribution, level-gap/boss/unique scaling, and engaged follower split.
- Layered TOML configuration (`data/SKSE/Plugins/Merit/Merit.toml`, `data/SKSE/Plugins/Merit/Presets/`, and recursive `data/SKSE/Plugins/Merit/Overrides/`) with comment-preserving saves and live reload.
- Optional FLICK v8 in-game settings panel and live XP feed.

## Build

Requires Visual Studio 2022/2026 C++ toolset, `VCPKG_ROOT`, and `COMMONLIB_SSE_FOLDER` (`CommonLibSSE-NG` `v16.13.0`):

```powershell
.\build.bat release configure
```

## License

GPL-3.0-or-later. See [LICENSE](LICENSE).
