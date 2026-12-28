# Aim Trainer ++

Track accuracy, shot speed and streaks on [Aim training by CoCo](https://steamcommunity.com/sharedfiles/filedetails/?id=1906378036) in Rocket League. Aim Trainer ++ adds a movable overlay and saves every attempt to a CSV so you can compare sessions later.

[Download Aim Trainer ++ for Windows](https://github.com/samuelkassi/aimtrainerpp/releases/latest/download/aimtrainerpp-windows-x64.zip) · [Release notes](https://github.com/samuelkassi/aimtrainerpp/releases/latest)

## Install

You need [BakkesMod](https://bakkesmod.com/) and a separate copy of the workshop map.

1. Close Rocket League. In the BakkesMod injector, choose **File > Open BakkesMod folder**.
2. Extract `aimtrainerpp-windows-x64.zip` into that folder. Merge the folders so the DLL ends up at `plugins\aimtrainerpp.dll`. Existing shot data stays in place.
3. Start Rocket League with BakkesMod. Open F6 and enter `plugin load aimtrainerpp`. Run `aim_status` to check the version and CSV location.
4. Load the map in Free Play and choose Normal, Easy or Survival. Open **F2 > Plugins > Aim Trainer ++** to adjust the panel.

To load automatically, add `plugin load aimtrainerpp` once to BakkesMod's `cfg\plugins.cfg`. Avoid running an older copy alongside it, which can duplicate shot logging.

## What it does

- Detects makes, misses, resets and Survival timeouts in the Normal, Easy and Survival modes.
- Measures shot speed just after your last touch.
- Shows makes, misses, accuracy, streaks and speeds. The current streak, session best and all-time best appear side by side. Each best matches the current mode and, in Normal, all three lobby switches. The lobby shows the completed session and the overall all-time best.
- Saves one row per shot to `shots.csv`, with the map's lobby settings (random drops, distance and target size) for each Normal mode shot.

Tracking and the overlay run only in Free Play on Coco's Aim Training map. Every drill entry starts a new session, even when you pick the same mode again. Totals, accuracy, speeds and session streaks start fresh. Your saved shots and all-time records stay intact.

## Settings

Open **F2 > Plugins > Aim Trainer ++**. You can change settings even while you're away from the map.

- Move the overlay with **Horizontal position** and **Vertical position**. These place its top left corner as a percentage of the screen. The panel stops at the edges so it stays visible. **Size** ranges from 25% to 300%. **Restore layout** returns it to the original position and size.
- Turn off **Show overlay** to train without the panel. Shots still count and save.
- **Count resets as misses** starts on. Turn it off to record future manual resets as `reset` without affecting accuracy or streaks.
- On the map, **Reset session** clears the current totals and streaks. It preserves saved shots and all-time records. A shot still in flight counts in the session where it finishes.
- Under **Shot history**, enter a full folder path without quotes and select **Apply folder**. **Use default folder** switches back. Existing files stay where they are. The plugin checks custom folders and existing default files when selected. It creates a new default CSV on the first shot.

### If a CSV warning appears

Open F6 for the cause. A slow destination can delay saving. Folder changes and shots are processed in order, and the plugin waits for queued writes on unload. A crash before the queue drains can lose pending shots. For the shortest delay, use a local folder.

- If the main file is locked or incompatible, the plugin tries `recovery\shots.csv` in its data folder. Close Excel or fix the folder. The first successful main write clears the destination warning. After a slow failed write, the plugin uses recovery for 30 seconds before trying again. Reapplying the folder retries immediately.
- Recovery rows stay in the recovery file. If both writes fail, copy the **Unsaved row** from F6 before closing the game.
- A history read error, record save error or unsaved shot keeps the warning visible. Resolve the problem and reapply the folder to recheck it. Reapplying cannot restore unsaved rows.

## Commands

Open the console with F6.

| Command | Effect |
|---|---|
| `aim_status` | Show the current totals, streaks and CSV location |
| `aim_session_reset` | Clear session statistics and session bests. Keep all-time records |
| `aimtrainerpp_overlay 0` | Hide the overlay and keep logging. Use 1 to show it |
| `aimtrainerpp_overlay_x 0.01` | Set horizontal position from 0 to 1. Default is 0.01 |
| `aimtrainerpp_overlay_y 0.30` | Set vertical position from 0 to 1. Default is 0.30 |
| `aimtrainerpp_overlay_size 1` | Set scale from 0.25 to 3. Default is 1 |
| `aimtrainerpp_reset_is_miss 0` | Leave manual resets out of your accuracy and streak. They count as misses by default |
| `aimtrainerpp_csv_folder "C:\path"` | Save `shots.csv` somewhere else. Use `local` for the default |

The default folder is `data\aimtrainerpp` inside BakkesMod, normally `%APPDATA%\bakkesmod\bakkesmod\data\aimtrainerpp`.

## Building

You need Windows, BakkesMod, and Visual Studio with the C++ desktop tools and a Windows 11 SDK. Pass the toolset you have, `v143` or `v145`. For a direct Visual Studio build, set `BAKKESMOD_SDK` to the SDK folder containing `include` and `lib`, then open `aimtrainerpp.sln` and build **Release | x64**.

```powershell
powershell -ExecutionPolicy Bypass -File tools\build.ps1 -Toolset v145
powershell -ExecutionPolicy Bypass -File tools\install.ps1
```

Close Rocket League before installing. The installer uses the registered BakkesMod location when its plugins folder exists, then falls back to the standard AppData location. It verifies the staged DLL and backs up any previous version under `build\backups`. If verification fails after replacement, it attempts to restore the old DLL. Keep the game closed until the installer finishes.

## Tests

The tests run the real plugin code against a small stand-in for the BakkesMod SDK, so they don't need the game.

```powershell
powershell -ExecutionPolicy Bypass -File tests\stage0.ps1
powershell -ExecutionPolicy Bypass -File tests\stage1.ps1
powershell -ExecutionPolicy Bypass -File tests\stage2.ps1
powershell -ExecutionPolicy Bypass -File tests\installer.ps1
```

Stage 0 covers the discovery logger that was used to work out how the map behaves. Stage 1 covers the shot tracker. Stage 2 works the settings page with a simulated mouse and keyboard. The installer tests use temporary files and simulate the registry and game state.

Optional replay checks need your own discovery recordings and labels. Run `tests\stage1.ps1 -ReplayCases <file.csv>` or use `-Recordings` with a local `docs\replay-cases.csv`. The manifest needs three columns. `Recording` names a folder under the plugin's `discovery` data directory. `Labels` names a TSV relative to the manifest. `ResultColumn` names the outcome column alongside `log_s` and `mode` in that TSV. Use `made`, `missed`, `reset` or `timeout` as outcomes.

## Credits

The Aim Training map is by Coco. This plugin only reads it and is not affiliated with the map or its author.

The [BakkesMod SDK](https://github.com/bakkesmodorg/BakkesModSDK) comes from your own BakkesMod install and is not included here.

The settings page uses Dear ImGui 1.75, included under its [MIT license](src/third_party/imgui/LICENSE.txt).

## License

Aim Trainer ++ is released under the [MIT License](LICENSE). Copyright (c) 2026 samuelkassi.
