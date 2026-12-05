# ModDeck

A Steam-style mod loader for Windows. ModDeck finds the games installed on your PC, shows which ones have a mod, and loads the mod into the game with one click.

**[Download the latest release](https://github.com/DoctorL1n/ModDeck/releases/latest)** · [Is it safe?](VERIFY.md) · [How it works](docs/HOW-IT-WORKS.md)

## Features
- **Library**: Steam-like shelves and grid with real artwork (from Steam's local cache, with a CDN fallback). Steam, Epic, GOG and loose game folders on every drive are found.
- **Supported / Unsupported tabs** with search. Click a game to open its page. Supported lists every game that has a mod, including games you don't have installed, with a button to get them on Steam.
- **Game page**:
  - a Load button with live step-by-step progress. If you cancel the launch in Steam, or click Cancel, ModDeck stops waiting for the game;
  - the mod's features, grouped by game mode;
  - developer, publisher and Steam store link;
  - the mod author;
  - the game build the mod was made for, compared with your installed build;
  - the graphics API the mod needs.
- **Mod status**: the mod author marks each mod Working, Testing or Broken. Players see the change live. Mods in Testing or Broken can't be loaded until they're fixed. A mod with no status yet shows "Status not set".
- **Accounts**: sign in with Discord or continue as a guest. Signing in adds bug reports per game build and mod requests.
- **Auto-update**: ModDeck checks GitHub Releases on launch and every 30 minutes. A "What's new" popup shows each version's changes.
- **Settings**: the gear at the top opens Settings: six color themes, and switches for animations, the startup intro, news pop-ups and the "What's new" window.
- **Mod updates and news**: a mod can get a new version without a ModDeck update. ModDeck downloads it from GitHub on first load and checks its signature and hash. News from the owner shows in the bell at the top. See [docs/REMOTE-MODS.md](docs/REMOTE-MODS.md).
- **Safety**: games with anti-cheat (VAC, EasyAntiCheat, BattlEye and others) are detected and never injected into. ModDeck is for single-player games only.

## Mods

| Game | Mod | Version | Graphics |
|---|---|---|---|
| [IN HEAT: Lustful Nights](https://store.steampowered.com/app/1962890/) | IN HEAT Mod Menu: in-game menu (press **INSERT**) with features for Security Office, Nightclub, Arcade and Dating Sim, plus progress and gallery unlocks | 0.3.1 | DirectX 11 / 12 |
| [Sex-Pop Demon Hunters](https://store.steampowered.com/app/4355490/) | Sex-Pop Demon Hunters Mod Menu: in-game menu (press **INSERT**) to win minigames or have them played for you, rhythm-game cheats, a stats and items editor and the full gallery | 0.1.1 | DirectX 11 / 12 |
| [SQUIRT GAME](https://store.steampowered.com/app/5038160/) | SQUIRT GAME Mod Menu: in-game menu (press **INSERT**) to win all six minigames or have them played for you, a no-fail mode, a hearts and score editor and the full gallery | 0.1.0 | DirectX 11 / 12 |

## Install
1. Download `ModDeck-Setup-<version>.exe` from [Releases](https://github.com/DoctorL1n/ModDeck/releases/latest).
2. Run it. The installer isn't code-signed yet, so Windows SmartScreen may say "Windows protected your PC". Click **More info → Run anyway**.
3. Open ModDeck, pick a supported game and click **Load**. ModDeck starts the game if it isn't running, then loads the mod.

ModDeck updates itself. You don't need to download new versions by hand.

## Safety and antivirus
The full source of the app, the injector and every mod is in this repository. Nothing is obfuscated or packed.

`injector.exe` uses the standard Windows DLL injection method, so some antivirus products flag it with a generic "injector" or "hacktool" detection. [VERIFY.md](VERIFY.md) explains how to check a release, lists its SHA-256 hashes and VirusTotal reports, and shows where to read each part of the code.

## Build from source
Requirements:
- Windows 10/11 x64
- Node.js 22+
- Visual Studio 2022 Build Tools with **Desktop development with C++**

```powershell
npm install
npm run build:native    # resources/bin/injector.exe
npm run build:inheat    # mods/in-heat/bin/InHeatMod.dll
npm run build:spdh      # mods/spdh/bin/SpdhMod.dll
npm run build:squirt-game  # mods/squirt-game/bin/SquirtGameMod.dll
npm run dev             # ModDeck with hot reload
npm run dist            # installer in dist/
```

Login, mod status and reports need a Supabase project. Copy `.env.example` to `.env` and follow [docs/ONLINE-SETUP.md](docs/ONLINE-SETUP.md). The loader works without it.

Other scripts:
- `npm run typecheck`
- `npm run build`
- `npm run icons` rebuilds `build/icon.ico` and `build/icon.png` from `resources/brand/dragon.svg`.

## Project layout

```
src/main/              Electron main process
  scanner/             drive scan, Steam (libraryfolders.vdf + appmanifests), Epic, GOG, engine + anti-cheat detection
  injector.ts          starts the game and runs injector.exe
  updater.ts           update check, download and SHA-512 check
  mods.ts              reads mods/<id>/mod.json and picks the installer's copy or a newer signed release
  remote/              mod release list, signature checks and downloads (see docs/REMOTE-MODS.md)
  media.ts             moddeck-media:// protocol for game artwork
  metadata.ts          developer, publisher and release date from the Steam store API (cached)
  auth.ts              local callback for Discord login
src/preload/           the window.moddeck bridge
src/renderer/          React UI
src/shared/            types, constants and changelog shared by all three
native/injector/       injector.exe (C++, LoadLibraryW injection)
native/in-heat/        InHeatMod.dll (C++, Dear ImGui menu + IL2CPP)
native/spdh/           SpdhMod.dll (C++, the same menu + Mono)
native/squirt-game/    SquirtGameMod.dll (C++, the same menu + Mono)
native/third_party/    Dear ImGui 1.93.1 and MinHook 1.3.4
mods/<id>/mod.json     one folder per mod; the built DLL goes in mods/<id>/bin/
supabase/schema.sql    database tables, row-level security rules and realtime
docs/                  how it works, online setup, releasing, remote mod updates
scripts/publish-mod.cjs  signs a mod release (scripts/mod-keygen.cjs makes the key)
```

## Adding a mod
1. Create `mods/<id>/mod.json` (copy `mods/in-heat/mod.json`). It holds:
   - the Steam app id;
   - the game's process name;
   - the DLL file name;
   - the game build it supports;
   - the feature tabs.
2. Put the built DLL in `mods/<id>/bin/`.
3. Restart ModDeck, or click rescan. The game moves to **Supported**.
4. In the owner panel, publish the mod's status so players see it.

To ship a new version of a mod to existing players without a ModDeck release, see [docs/REMOTE-MODS.md](docs/REMOTE-MODS.md#publishing-a-mod-update).

A feature's `status` can be `planned`, `beta` or `ready`. Anything other than `ready` shows a small label.

## Virustotal

Scans of the v0.2.1 release files. Their SHA-256 hashes are in [VERIFY.md](VERIFY.md).

- [InHeatMod.dll](https://www.virustotal.com/gui/file-analysis/ZjViNjZhNzdiYzk2MDk2YzM1ZDk1MDU2NTlkMjA4N2E6MTc5NjMxMTU0OQ==)
- [ModDeck-Setup-0.2.1](https://www.virustotal.com/gui/file-analysis/OTE3ZWE2OTZmNDkxYzgxNzA3YWFhZjgwYzM3MjI5NGM6MTc5NjMxMTM5NQ==)
- [Injector](https://www.virustotal.com/gui/file/ae8eae2b7b5b3b10b6df7068463cbad32e812e733424943e2052fda4256d8807?nocache=1)

## Releasing
See [docs/RELEASING.md](docs/RELEASING.md).

## Third-party code
- [Dear ImGui](https://github.com/ocornut/imgui) 1.93.1, MIT license: `native/third_party/imgui-1.93.1/LICENSE.txt`
- [MinHook](https://github.com/TsudaKageyu/minhook) 1.3.4, BSD 2-Clause license: `native/third_party/minhook-1.3.4/LICENSE.txt`
- The app is built with Electron, React and the npm packages listed in `package.json`.

ModDeck isn't affiliated with Valve, Steam or any game's developer or publisher.
