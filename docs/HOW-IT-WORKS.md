# How ModDeck works (for reviewers and virus checks)

This page explains what ModDeck and its mods do on your PC. Use it to check a download, or to answer a site's malware review. Everything described here is in this repository's source code.

## What's in the installer
`ModDeck-Setup-<version>.exe` is an NSIS installer built by electron-builder. It isn't code-signed yet, so Windows SmartScreen may warn the first time it runs. It installs per-user to `%LOCALAPPDATA%\Programs\ModDeck` and contains:

| File | What it is | Source |
|---|---|---|
| `ModDeck.exe` + `resources\app.asar` | The ModDeck app (Electron, React, TypeScript) | `src/` |
| `resources\bin\injector.exe` | Small helper that loads a mod DLL into a running game. It also lists Steam's window titles (see [Following a Steam launch](#following-a-steam-launch-from-v033)) | `native/injector/injector.cpp` |
| `resources\mods\in-heat\bin\InHeatMod.dll` | The IN HEAT: Lustful Nights mod (in-game menu) | `native/in-heat/src/` |
| `resources\mods\in-heat\mod.json` | Feature list and settings shown on the game page | `mods/in-heat/mod.json` |
| `resources\mods\spdh\bin\SpdhMod.dll` | The Sex-Pop Demon Hunters mod (in-game menu) | `native/spdh/src/` |
| `resources\mods\spdh\mod.json` | Feature list and settings shown on the game page | `mods/spdh/mod.json` |
| `resources\mods\squirt-game\bin\SquirtGameMod.dll` | The SQUIRT GAME mod (in-game menu), from v0.3.5 | `native/squirt-game/src/` |
| `resources\mods\squirt-game\mod.json` | Feature list and settings shown on the game page | `mods/squirt-game/mod.json` |

## How a mod is loaded (why antivirus may flag it)
ModDeck loads mods into the game's process with the standard Windows **DLL injection** method. Trainers and many mod loaders use the same method. `injector.exe` does this:

1. Finds the game process by name (for example `IN HEAT.exe`). It waits until the game has loaded its script runtime: `GameAssembly.dll` for IL2CPP games, `mono-2.0-bdwgc.dll` for Mono games.
2. `OpenProcess` on that one process.
3. `VirtualAllocEx` + `WriteProcessMemory`: writes the mod DLL's file path into the game.
4. `CreateRemoteThread` → `LoadLibraryW`: the game loads the DLL from that path.

Antivirus heuristics flag this API pattern, so `injector.exe` can show up as a generic "injector" or "hacktool" detection. That's a false positive: it only touches the game process the user chose, and only loads DLLs that ship with ModDeck or signed mod updates from ModDeck's own GitHub repository (see below).

ModDeck **refuses** games that have anti-cheat (VAC, EasyAntiCheat, BattlEye and others are detected in the install folder). It only loads mods into single-player games.

## Following a Steam launch (from v0.3.3)
When ModDeck starts a Steam game, Steam may show a window first, such as "choose a launch option". If the player cancels that window, ModDeck should stop waiting for the game. To see this, ModDeck follows the launch:

1. It reads the new lines of Steam's own log, `<Steam folder>\logs\console_log.txt`, once a second. Steam writes each launch step there, for example when it waits for the player or starts the game.
2. Steam writes nothing when a window is cancelled. So while Steam waits for the player, ModDeck runs `injector.exe windows --process steamwebhelper.exe` once a second. This lists the titles of Steam's visible windows with `EnumWindows` and `GetWindowTextW`. It doesn't open Steam's process or read its memory.
3. When the window titled with the game's name closes and Steam doesn't go on with the launch, ModDeck stops waiting and says the launch was cancelled.

It stops following the launch as soon as the game is running. ModDeck only reads here: it writes nothing and sends nothing anywhere. The code is in `src/main/steamLaunch.ts`.

## What the IN HEAT mod DLL does
- Draws an in-game menu with Dear ImGui by hooking the game's Direct3D 11/12 `Present` call (MinHook).
- Reads and changes game state through the Unity IL2CPP runtime API (`il2cpp_*` exports of `GameAssembly.dll`). Examples: keeping sanity full, unlocking the gallery while a switch is on.
- **Makes no network connections.** The DLL and `injector.exe` contain no networking code.
- Writes only these files:
  - `%LOCALAPPDATA%\ModDeck\InHeatMod\InHeatMod.log` and `settings.ini`
  - `%LOCALAPPDATA%\ModDeck\status\<process id>.json`, which tells ModDeck the game's graphics API
  - A backup copy of the game's save folder (`...\ModDeck-backups\<date>`), made before any "Unlock all" or "Reset" button changes the save

## What the Sex-Pop Demon Hunters mod DLL does
- Draws the same in-game menu as the IN HEAT mod (Dear ImGui on the game's Direct3D 11/12 `Present`).
- Reads and changes game state through the Mono embedding API (`mono_*` exports of the game's `mono-2.0-bdwgc.dll`). Examples: winning the minigame being played, playing it for you (Autoplay calls the same game methods the minigame's buttons call), keeping rhythm-game HP full, adding items.
- Hooks five of the game's own methods so its features run on the game's main thread and menu clicks don't reach the game. Mono compiles C# methods to machine code at runtime; the mod asks Mono for that code and hooks it with MinHook. When MinHook can't place its hook (it needs free memory within 2 GB of the code), the mod writes a 14-byte jump instead, while the game's other threads are paused (`native/spdh/src/jithook.cpp`).
- **Makes no network connections.**
- Writes only these files:
  - `%LOCALAPPDATA%\ModDeck\SpdhMod\SpdhMod.log` and `settings.ini`
  - `%LOCALAPPDATA%\ModDeck\status\<process id>.json`
  - Before the first stat or item change of a session, a backup in `%LOCALAPPDATA%\ModDeck\SpdhMod\backups\save-<date>\`: a copy of the game's save folder, and the game's Unity settings from the registry as `prefs.reg`. The registry is only read.

## What the SQUIRT GAME mod DLL does
- Draws the same in-game menu (Dear ImGui on the game's Direct3D 11/12 `Present`).
- Reads and changes game state through the Mono embedding API, like the Sex-Pop Demon Hunters mod. Examples: winning the minigame on screen, playing it for you (Autoplay gives the inputs a player would), taking a missed marble back with No fail, and changing hearts and score through the game's own services.
- Hooks four of the game's own methods, the same way as the Sex-Pop Demon Hunters mod (`native/squirt-game/src/jithook.cpp`): two per-frame updates, so its features run on the game's main thread; the game's input reader, so menu clicks don't advance the story; and the game's handler for minigame results, so the mod knows when a minigame was won.
- **Makes no network connections.**
- Writes only these files:
  - `%LOCALAPPDATA%\ModDeck\SquirtGameMod\SquirtGameMod.log` and `settings.ini`
  - `%LOCALAPPDATA%\ModDeck\status\<process id>.json`
  - Before the first hearts or score change of a session, a backup in `%LOCALAPPDATA%\ModDeck\SquirtGameMod\backups\save-<date>\`: a copy of the game's save folder (in `files\`), and the game's Unity settings from the registry as `prefs.reg`. The registry is only read.

## What the ModDeck app connects to
There is no tracking or analytics. The app talks to:

| Service | Why |
|---|---|
| Supabase (`*.supabase.co`) | Discord login, mod status, bug reports and mod requests. Only the public "publishable" key is in the app; database rules limit what each user can read and write. |
| Discord (through Supabase) | Optional login with Discord's standard scopes. The login page opens in your web browser. Supabase stores your Discord name, avatar and email; ModDeck only shows the name and avatar (loaded from `cdn.discordapp.com`). |
| Steam Web API and Steam CDN (`api.steampowered.com`, `store.steampowered.com`, `shared.cloudflare.steamstatic.com`, `shared.steamstatic.com`, `shared.akamai.steamstatic.com`) | Game names, artwork and store search |
| GitHub Releases (`github.com/DoctorL1n/ModDeck`) | Update checks: reads `latest.yml` and downloads a newer installer, which is verified with SHA-512 before it runs |
| GitHub Releases (`github.com/DoctorL1n/ModDeck-mods`) | From v0.3.0: newer versions of a mod DLL, downloaded the first time that version is loaded. See [Mod updates](#mod-updates-from-v030). |
| `127.0.0.1:47321` (your own PC) | Receives the Discord login redirect, only while a login is in progress |

To find games, ModDeck reads local launcher files: Steam `.acf` manifests, Epic and GOG install data, and folders on your drives. Steam app ids are sent to Steam's API to fetch names and artwork. Nothing about your games is sent to ModDeck's own server, except a mod request you send yourself, which holds just that game's name and Steam id.

## Mod updates (from v0.3.0)
A mod can get a new version without a new ModDeck installer:

1. The owner builds the DLL and signs a record of it with an Ed25519 key that stays on the owner's PC. The record holds the version, the download URL, the file's size and SHA-256, and the mod's `mod.json`.
2. The DLL goes on GitHub Releases in `DoctorL1n/ModDeck-mods`. The record and signature go in ModDeck's Supabase database, which only the owner can write to.
3. ModDeck reads the list at startup, every 30 minutes and on Rescan. It ignores any record whose signature doesn't match the public key built into the app (`MOD_SIGNING_KEYS` in `src/shared/constants.ts`, fingerprint `821e ab8e 3df6 296f`).
4. When you load that mod, ModDeck downloads the DLL once to `%LOCALAPPDATA%\ModDeck\mods\<id>\<version>\`, then checks its size and SHA-256 against the signed record. It checks the hash again before every load. A file that doesn't match is deleted and never loaded.

The owner can also unpublish a version (players go back to the previous one) or revoke it (ModDeck refuses to load it, even if already downloaded). The full design is in [REMOTE-MODS.md](REMOTE-MODS.md).

## Building it yourself
Requirements: Windows 10/11 x64, Node.js 22+, and Visual Studio 2022 Build Tools with "Desktop development with C++".

```powershell
npm install
npm run build:native    # injector.exe
npm run build:inheat    # InHeatMod.dll
npm run build:spdh      # SpdhMod.dll
npm run build:squirt-game  # SquirtGameMod.dll
npm run dist            # installer in dist\
```

Copy `.env.example` to `.env` and fill in your own Supabase project for login and online features. The mod loader works without it.

Third-party code: Dear ImGui 1.93.1 (MIT) in `native/third_party/imgui-1.93.1` and MinHook 1.3.4 (BSD 2-Clause) in `native/third_party/minhook-1.3.4`, both unmodified. ImGui's `examples` folder isn't in the repository, because it ships prebuilt GLFW libraries that ModDeck doesn't use.

MSVC and Electron builds embed timestamps, so a rebuild won't be byte-for-byte identical to a release. It will contain the same code.

## Checking a release file
Each release lists SHA-256 hashes of its files. To check a download:

```powershell
Get-FileHash .\ModDeck-Setup-0.3.5.exe -Algorithm SHA256
```

You can also upload the file to https://www.virustotal.com and compare the result with the report linked on the release.
