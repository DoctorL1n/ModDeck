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
- [ ] Clicks on the open menu don't advance dialogue or press the game's buttons.
- [ ] Win this minigame: test each of Slaps, Arm Wrestling, Boss Fight, Graffiti, Neon Bar, Snake, Rhythm, Gym and Puzzle.
- [ ] Auto-win on the other minigames (only the rhythm game is confirmed).
- [ ] Autoplay in each of: Boss Fight, Arm Wrestling, Neon Bar, Gym, Slaps, Puzzle (the rhythm game works; long notes not seen yet). Watch the log for `autoplay: playing the ...` and the "inputs" counter in the menu.
- [ ] Rhythm game: No damage (the counter goes up on misses) and Ultimate always ready.
- [ ] Player page: +/- on stats and items, and the changes stick after saving and reloading.
- [ ] A backup appears in `%LOCALAPPDATA%\ModDeck\SpdhMod\backups\` before the first change.
- [ ] Show the full gallery opens every scene and art card; turning it off returns the gallery to normal.
- [ ] FPS unlocker, FPS counter and live game info.

Log: `%LOCALAPPDATA%\ModDeck\SpdhMod\SpdhMod.log`.
