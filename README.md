# Merit

Clean-room character progression and decoupled leveling SKSE plugin for Skyrim Special Edition (`1.5.97`, `1.6.1170`, `1.7.104`).

- Single universal DLL (`Merit.dll`), zero `.esp`, zero `.swf`.
- Layered TOML configuration (`Data/SKSE/Plugins/Merit/Merit.toml` and `Presets/*.toml`) with comment-preserving in-game saves and live reload.
- Optional FLICK v8 settings UI (`ItzIvy05/Show-Player-In-Inventory/src/SettingsUI.cpp:565-571`).

## Build

Requires Visual Studio 2022/2026 C++ toolset, `VCPKG_ROOT`, and `COMMONLIB_SSE_FOLDER` (`CommonLibSSE-NG` `v16.13.0`):

```powershell
Set-Location "C:\Development\Merit"
& .\build.bat release configure
```

## License

GPL-3.0-or-later. See [LICENSE](LICENSE).
