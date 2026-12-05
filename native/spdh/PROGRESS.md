# Sex-Pop Demon Hunters mod: status

Game: Steam 4355490, `SPDH.exe`, Unity 6000.3.9f1 with **Mono** (`mono-2.0-bdwgc.dll`), build 27089031. DirectX 11 by default.

## Verified (2026-12-04)
- Injected by ModDeck's `injector.exe` (`--wait-module mono-2.0-bdwgc.dll`). Every class, method and field resolved.
- All five hooks are installed, and the log shows "main thread is ticking".
- MinHook can't place its hooks on Mono's JIT code in this game: it reports `MH_ERROR_MEMORY_ALLOC`, because no memory is free within 2 GB of the code. `jithook.cpp` falls back to a 14-byte absolute jump.
- The menu renders in the test host on all four pages (`build.ps1 -Test`, then `SPDHMOD_TEST_DEMO=1` and `SPDHMOD_TEST_TAB=0..3`).
- In the game (the user's test): INSERT opens and closes the menu, and the items list fills in (10 items among 137 presets). The gallery switch turns on and restores (log only; the gallery itself wasn't checked).
- Auto-win won the rhythm game; the user confirmed it works.
- Autoplay: every class, field and method it uses resolved in the game (`autoplay: find=1 rhythm=1 boss=1 gym=1 slaps=1 puzzle=1`, plus Ultimate and long notes). The test host shows its row.
- Autoplay plays the rhythm game: the score and combo climbed, HP stayed 7/7 with No damage off (no misses), and the Ultimate fired by itself.
- The first build faulted every frame: `mono_gchandle_get_target` in this Mono takes a 32-bit handle (`mov ebx, ecx`) although handles are 64-bit pointers. `mono.cpp` now uses the `_v2` handle functions, and faults log their address (`exception 0x... at Module.dll+0x...`).

## 0.1.1 (2026-12-05)
Fixes found while testing the SQUIRT GAME mod in its game, which shares this code:
- Clicks on the open menu pressed the game button under them when the menu closed. The game's UI input (`VirtualCursorBaseInput`, see the notes below) records each press and release as it happens and only clears them after the module runs, and the mod skips `EventSystem.Update` while the menu is open. While the menu is open the module and its input are now turned off (`Behaviour.enabled`), which clears what the input holds; it starts from the buttons' current state when it's turned back on.
- The Win row said "Done" during a new minigame after any earlier win, and "Start a minigame first" while one was paused or over. It now says why the button is off: no minigame, paused, already won, already over, or not running yet.
- Renderer status: `UnityPlayer.dll` always loads `opengl32.dll`, so a first start with no frame after 12 s was reported to ModDeck as OpenGL. `game.cpp` now reads `SystemInfo.graphicsDeviceType` on the main thread the first time it ticks, and until then `dllmain.cpp` reports "starting" (for up to 30 minutes instead of 2).
- A plain click on the menu, without moving it, no longer saves `menu_x`/`menu_y`.
- The top bar measures the breadcrumb before it sizes the live chip, so the chip gets all the room that's left.
- Checked and not needed: the win-detection fix. Win and Auto-win count when `CheatWin()` returns, so a minigame the game resets right after its result can't be missed.
- Test host: `SPDHMOD_TEST_MINIGAME_STATE=<n>` sets the demo minigame's state (-1 for none on screen), to check the Win row's notes.

Checked in the game (2026-12-05):
- The log shows `SpdhMod 0.1.1 loaded`, `unity: input guard=1 (input source 1)` and `unity: graphics device type 2`, and the status file says `"renderer":"d3d11"`.
- Clicks on the open menu stay in the menu: clicking a menu row over the game's GALLERY button, then closing the menu, doesn't open the gallery. The game's buttons work as usual after the menu closes.
- The Win row says "Start a minigame first" with no minigame on screen.
- A plain click on the menu leaves `settings.ini` untouched (its modified time doesn't change), and a drag saves the new position. The live chip shows its whole text next to the breadcrumb.

## Autoplay (`src/autoplay.cpp`)
Runs once per frame (deduplicated with `Time.frameCount`, since two hooks call `Tick`). It uses the inputs the minigames' own buttons use:

| Minigame | What autoplay does |
|---|---|
| Rhythm game | Presses each lane's `AdvancedButton` (the keyboard does the same through `RhythmInputMapper`) 0.01 s before a note's time, holds long notes to their end, fires `RunUltimate()` when the meter is full |
| Boss Fight | `NoteButtonSpawner.Catch()` up to 0.08 s before each note (a note becomes a miss once its time passes) |
| Arm Wrestling | `Click()` while the slider is in the middle 60 % of the zone |
| Neon Bar | `StartCharge()` 0.3 s after Ready, `Release()` when the landing point is on the target |
| Gym | `GymFieldView.Tap()` on the gold line, or just past it inside the good zone |
| Slaps | Dodges real swings, counters, attacks on its turn, taps the super-attack keys in order |
| Puzzle | `SetNewPosition()`: one piece into place every 0.5 s (the card between puzzles is left to the player) |

Graffiti and Snake aren't played. The menu says "Can't play ...; use Win or Auto-win" for them. With Autoplay on, Auto-win skips the minigames Autoplay plays.

## Still to test in-game (then flip `beta` to `ready` in `mods/spdh/mod.json`)
- [x] Clicks on the open menu don't advance dialogue or press the game's buttons: click a menu row that sits over a game button, close the menu, and nothing happens in the game. The log shows `unity: input guard=1 (input source 1)`.
- [x] The log shows `unity: graphics device type 2`, and `%LOCALAPPDATA%\ModDeck\status\<pid>.json` says `"renderer":"d3d11"`.
- [ ] Win row: "Unpause the minigame first" while paused, "Already won" after a win ("Start a minigame first" is done).
- [x] A plain click on the menu doesn't save its position.
- [ ] Win this minigame: test each of Slaps, Arm Wrestling, Boss Fight, Graffiti, Neon Bar, Snake, Rhythm, Gym and Puzzle.
- [ ] Auto-win on the other minigames (only the rhythm game is confirmed).
- [ ] Autoplay in each of: Boss Fight, Arm Wrestling, Neon Bar, Gym, Slaps, Puzzle (the rhythm game works; long notes not seen yet). Watch the log for `autoplay: playing the ...` and the "inputs" counter in the menu.
- [ ] Rhythm game: No damage (the counter goes up on misses) and Ultimate always ready.
- [ ] Player page: +/- on stats and items, and the changes stick after saving and reloading.
- [ ] A backup appears in `%LOCALAPPDATA%\ModDeck\SpdhMod\backups\` before the first change.
- [ ] Show the full gallery opens every scene and art card; turning it off returns the gallery to normal.
- [ ] FPS unlocker, FPS counter and live game info.

Log: `%LOCALAPPDATA%\ModDeck\SpdhMod\SpdhMod.log`.

## Notes from the game's code
- MiniGameStates (`ru.vortex.sdk.minigames.dll`): 0 Off, 1 Play, 2 Win, 3 Fail, 4 Paused, 5 Loading.
- UI input: the only EventSystem is a prefab in `resources.assets` (none of the 462 Addressables bundles has one). It has `VirtualCursorInputModule`, a `StandaloneInputModule` whose input override is `VirtualCursorBaseInput`. That input listens to `VirtualCursorBus` and sets `_down`/`_up` per button as presses happen; `EndFrame()` clears them after `Process()` and in `ActivateModule()` and `OnDisable()`. `OnEnable()` starts from the buttons' current state.
