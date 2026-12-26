# Aim Trainer ++

A BakkesMod plugin for Rocket League that tracks your shots on Coco's Aim Training workshop map. It logs every make and miss with its speed, and shows your accuracy and streaks on screen.

**In development.** There is no release yet. The plugin, its commands and its files still use the working name `aimcompanion`, which will change.

## What it does

- Detects makes, misses, resets and Survival timeouts in the Normal, Easy and Survival modes.
- Measures shot speed just after your last touch.
- Shows makes, misses, accuracy, current streak, all-time best streak and speeds in an overlay.
- Saves one row per shot to `shots.csv`, with the map's lobby settings (random drops, distance and target size) for each Normal mode shot.

It works in freeplay on that one map and does nothing anywhere else.

## Commands

Open the console with F6.

| Command | Effect |
|---|---|
| `aim_status` | Show the current totals, streaks and CSV location |
| `aim_session_reset` | Start a new session. Your all-time best is kept |
| `aimcompanion_overlay 0` | Hide the overlay and keep logging. Use 1 to show it |
| `aimcompanion_reset_is_miss 0` | Leave manual resets out of your accuracy and streak. They count as misses by default |
| `aimcompanion_csv_folder "C:\path"` | Save `shots.csv` somewhere else. Use `local` for the default |

The default folder is `%APPDATA%\bakkesmod\bakkesmod\data\aimcompanion`.

## Building

You need Windows, BakkesMod, and Visual Studio with the C++ desktop tools and a Windows 11 SDK. Pass the toolset you have, `v143` or `v145`.

```powershell
powershell -ExecutionPolicy Bypass -File tools\build.ps1 -Toolset v145
powershell -ExecutionPolicy Bypass -File tools\install.ps1
```

Close Rocket League before installing. The install script backs up the DLL it replaces.

## Tests

The tests run the real plugin code against a small stand-in for the BakkesMod SDK, so they don't need the game.

```powershell
powershell -ExecutionPolicy Bypass -File tests\stage0.ps1
powershell -ExecutionPolicy Bypass -File tests\stage1.ps1
```

Stage 0 covers the discovery logger that was used to work out how the map behaves. Stage 1 covers the shot tracker. Checks starting with `BUG` are known faults and fail until they are fixed.

## Credits

The Aim Training map is by Coco. This plugin only reads it and is not affiliated with the map or its author.

The [BakkesMod SDK](https://github.com/bakkesmodorg/BakkesModSDK) comes from your own BakkesMod install and is not included here.
