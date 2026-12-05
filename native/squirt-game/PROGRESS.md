# SQUIRT GAME mod: status

Game: Steam 5038160, `Squirt-Game.exe`, Unity 6000.0.59f2 with **Mono** (`mono-2.0-bdwgc.dll`) and the Naninovel engine, build 26215190. DirectX 11 by default.

## Verified in the game (2026-12-05, first build)
- Injected by ModDeck's `injector.exe` (`--wait-module mono-2.0-bdwgc.dll`). Every class, method and field resolved (`6 of 6 known`). All three game hooks went in with MinHook (`MH_OK`; no absolute-jump fallback needed here), and the log shows "main thread is ticking".
- The menu renders on Direct3D 11 at 2560x1440. INSERT opens and closes it, and the minigame on screen pauses while it's open.
- Hearts editor: +1 and -1 with Cassie. The save was backed up first (3 files and 16 settings to `%LOCALAPPDATA%\ModDeck\SquirtGameMod\backups\`).
- Score editor: +100 and -100; the game's own score display follows.
- Open the whole gallery: 5 scenes and 4 minigame replays open (the game had the switch off).
- Win this minigame: Red Light Green Light and Marbles were both won (Marbles 25 of 25, with every story line played).
- Autoplay: Tug of War (the bar to 100 %, the opponent never past 25 %), Honeycomb (9 of 9 steps) and Marbles (25 of 25 hit, no misses).
- No fail: in Marbles, marbles left to expire cost no life (5 misses left all along).
- Live game info: the minigame, its state, progress and detail (opponent, step, hits and misses) are shown.

## Verified in the game (2026-12-05, second build)
- The log shows `unity: input guard=1` and `unity: graphics device type 2`, and the status file says `"renderer":"d3d11"`.
- Clicks on the open menu stay in the menu: clicking a menu row over the game's SETTINGS button, then closing the menu, doesn't open the settings.
- A plain click on the menu leaves `settings.ini` untouched (its modified time doesn't change), and a drag saves the new position. The header chip's text isn't cut short.
- Win row: "Start a minigame first" with no minigame on screen, and "Winning…" while Win finishes a run.
- Auto-win won Tug of War (`auto-win: Tug of War won`), and its switch showed "Active · 1 won" during the next run.
- Red Light no longer stops at 100 %: Auto-win (the same steps as Win) and Autoplay both won it (`autoplay: Red Light Green Light won`).
- Win won a Marbles replay.
- The game recorded all four runs as won: its `Player.log` lists the achievements after each, which only `UnlockAchievement("nailed_it")` did here, and the game calls that for a won run only.

## Verified in the game (2026-12-05, third build)
- The log shows `hook AchievementService.HandleMiniGameFinished at ...: MH_OK`.
- Bug 8 is fixed: the same two runs now log `auto-win: Red Light Green Light won` and `win: Marbles won`. The game's `Player.log` lists the achievements after each, so it recorded both as won too.
- Win row: "Already over" under a lost run's DEFEAT window (No fail off, Marbles left to run out of misses), with the Win button off.

## Bugs testing found
1. A slow first start (80 s to the first frame) was reported to ModDeck as OpenGL, because `UnityPlayer.dll` always loads `opengl32.dll`. The renderer status now comes from Unity's `SystemInfo.graphicsDeviceType`, read on the main thread. Checked in the game.
2. Win and Autoplay on Red Light stopped at 100 % without winning. The game lets the bar sink every frame the cursor isn't moving before it checks for 1, and a story point sits at 1.0. Both now mark the bar full the way the game does. Checked in the game.
3. Clicks on the open menu reached the game when the menu closed: the Input System's UI module keeps pointer events that arrive while `EventSystem.Update` is skipped. The module is now turned off while the menu is open. Checked in the game.
4. Won runs were logged as "closed before it was won" and didn't count for Auto-win: the game resets a won minigame in the frame its result comes in. The mod read the result the game records instead (see the notes); that wasn't enough either (bug 8).
5. The Win row said "Done" during a new run after any earlier win. It now shows only the state of the run on screen, and the button is off once the run is over. "Start a minigame first", "Winning…" and "Already over" checked in the game.
6. The live game info could show one miss too many for a moment with No fail on. It now reads the minigame after No fail's change.
7. The header chip's text was cut short (the breadcrumb wasn't measured), and a plain click on the menu saved its position. Both fixed and checked in the game.
8. Found with the second build, fixed in the third and checked in the game: Red Light Auto-win and Marbles Win were logged as "closed before its result", and not counted, although the game recorded both as won. The mod's tick runs every 45 ms, and the game clears a won run's record within a frame or two of its result; at the end of a replay `ResetService` clears all of it, script name included. Tug of War and the Autoplay run were logged right only because a tick happened to fall in between. The mod now hooks one of the game's own result listeners (`AchievementService.HandleMiniGameFinished`) and ends the run with the result the game hands out. The game's record is only the fallback, for a run that ends without a result (skipped or stopped) or if the hook can't go in.

## Still to test in the game (then flip `beta` to `ready` in `mods/squirt-game/mod.json`)
- [x] The log shows `unity: graphics device type 2`, and `%LOCALAPPDATA%\ModDeck\status\<pid>.json` says `"renderer":"d3d11"`.
- [x] The log shows `hook AchievementService.HandleMiniGameFinished at ...: MH_OK` (bug 8's fix).
- [x] Red Light: Auto-win logs `auto-win: Red Light Green Light won`, and Autoplay logs `autoplay: Red Light Green Light won`. Win uses the same steps as Auto-win and logs the same way (checked on Marbles).
- [x] Marbles Win logs `win: Marbles won`.
- [x] Click a menu row that sits over a game button, close the menu: nothing happens in the game.
- [x] A plain click on the menu doesn't save its position.
- [x] Auto-win on one minigame: `auto-win: Tug of War won`, and the switch shows "1 won".
- [x] Win row: "Start a minigame first" with none on screen, "Already over" under a lost run's result window.
- [ ] Numpad Puzzle and Rummage Through (story only, not in the gallery): Win, Autoplay, and the Numpad code in the live game info.
- [ ] Red Light and Tug of War No fail; FPS unlocker and FPS counter.
- [ ] Direct3D 12 (`-force-d3d12`).

Log: `%LOCALAPPDATA%\ModDeck\SquirtGameMod\SquirtGameMod.log`. Settings: `settings.ini` next to it.

## Notes from the game's code (build 26215190)
- Services: `Engine.GetService(Type)` and `Engine.GetConfiguration(Type)`. Both fail until `Engine.Initialized` is true.
- Current minigame: `MiniGamesManager._activeMiniGame`. The game reuses each minigame object for every run of it.
- Results: a minigame calls the result callback `RunMiniGame` gives it, which sets `MiniGamesManager._state.miniGameResult` and calls `onGameFinished(bool win)` (not for a cancelled or replaced run). Its listeners are `MiniGameFinishWindowUI.ShowFinishWindow` and the private `AchievementService.HandleMiniGameFinished`. On a win the finish window hides itself (`_autoContinueOnWin`); `RunMiniGame` waits until it's hidden (checked in UniTask's Update loop, before the scripts' `Update`), then `ResumeScript` clears `currentMiniGameName`, sets `_activeMiniGame` to null and resets the minigame. A lost run stays on screen under the finish window until the player retries (`RestartMiniGame`) or closes it. Skip (`SkipMiniGame`) records a loss without calling `onGameFinished`; `ForceStopMiniGame` keeps the name and records nothing; `ResetService` clears everything, script name included, and a replay ends with it (`finishNarrativeAdult`).
- Pause a minigame while the menu is open: call `MiniGamePauseMenuService.Pause()` (private) every tick while the menu is open. When the menu closes, call `Resume()` unless the game's own pause menu (`pauseUI`) is visible.
- The game's pause menu is `Naninovel/UI/PauseUI`. Its Exit button (`ControlPanelTitleButton`) goes back to the title screen after asking; it doesn't quit the game.
- Input: the UI runs on the Input System's `InputSystemUIInputModule`. Turning it off (`Behaviour.enabled = false`) drops pointer events it was holding.
- Graphics: `SystemInfo.graphicsDeviceType` is 2 for Direct3D 11, 18 for Direct3D 12, 21 for Vulkan, and 0, 8, 11 or 17 for OpenGL. `UnityPlayer.dll` imports `OPENGL32.dll` whatever it renders with.
- A story is running when the engine is initialized, the title screen (`ITitleUI`) and loading screen (`ILoadingUI`) aren't visible, and no gallery replay runs (`NarrativeGalleryManager.IsNarrativeGalleryActive()`). A replay's state is thrown away afterwards.
- Gallery replays: each minigame replay asks for a girl first; Escape ends a scene replay. Steam achievements unlock in replays too.
- Hearts: `GirlParametersService.GetGirlScore(id)` and `AddGirlScore(id, amount)`, which has no lower limit (keep hearts at 0 or more). Girls: Cassie, Ronnie, Alicia, Donna, Jane (`AchievementService.RelationshipGirls`). The story's `addGirlScore` commands add up to 36 per girl across all branches.
- Score: `PlayerScoreService.GetScore()` and `AddScore(amount)` (stops at 0). The story also spends it.
- Steam achievements set off by these values: 5 hearts with all five girls, 15,000 score, a minigame won without failing in that run.
- Gallery: `NarrativeGalleryConfiguration.openGallery` opens every scene, minigame replay and picture. The gallery reads it when it opens.
- Red Light: while the cursor isn't moving, `_progress` sinks by `_lessSpeedArg * dt` before the check for 1 sets `_progressFull`; the run is won when `_progressFull` and not paused. One story point sits at 1.0.
- Marbles in the story: 25 marbles, 5 misses allowed, one every 0.5 to 2 s. No fail can safely take misses back once per tick.
- Hooks: `EventSystem.Update`, `Naninovel.RuntimeBehaviour.Update` (private), `Naninovel.InputSampler.SetInputValue(float)`, `Naninovel.U.Achievement.AchievementService.HandleMiniGameFinished(bool)` (private). The last one's detour compiles to a jump to the original, so no native frame sits between managed frames while the game's code runs (Mono can't unwind a managed exception through one).
- `Player.log` lists the achievements whenever `UnlockAchievement` runs. In a minigame run that's `HandleMiniGameFinished(true)` with no failure in the run (`nailed_it`), so the list after a run shows it was won.
