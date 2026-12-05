# Verifying ModDeck (for Nexus Mods and other reviewers)

This page is for anyone who reviews a ModDeck download for malware, such as a Nexus Mods file moderator. It lists:
- what each release file is;
- the release files' hashes and VirusTotal reports;
- why some antivirus products flag one file;
- where in this repository to read the code for each part.

For a longer description of the app, see [docs/HOW-IT-WORKS.md](docs/HOW-IT-WORKS.md).

## Short version
- **ModDeck** is a mod loader for single-player Windows games, built with Electron. It finds installed games and loads a mod DLL into one game the user picks.
- **The source code is complete** and matches the release. Nothing is obfuscated or packed. The Electron app code is a plain `app.asar` archive, so it can be unpacked and compared with `src/`.
- **Mod updates (from v0.3.0)**: besides the mods in the installer, ModDeck can download a newer mod DLL from this project's GitHub repository [DoctorL1n/ModDeck-mods](https://github.com/DoctorL1n/ModDeck-mods/releases). It loads one only if the release is signed with the owner's Ed25519 key (fingerprint `821e ab8e 3df6 296f`, public key in [`src/shared/constants.ts`](src/shared/constants.ts)) and the file's SHA-256 matches the signed record. See [docs/REMOTE-MODS.md](docs/REMOTE-MODS.md). Up to v0.2.2, every mod is in the installer and nothing is downloaded except app updates.
- **`injector.exe`** uses the standard `CreateRemoteThread` + `LoadLibraryW` DLL injection method. Trainers and many mod loaders use the same method, so some antivirus products detect it as a generic "injector" or "hacktool". It opens only the game process ModDeck names, never runs on its own, and has no network code. From v0.3.3 it can also list the titles of Steam's windows, so ModDeck notices a cancelled Steam launch.
- **ModDeck refuses games with anti-cheat** (VAC, EasyAntiCheat, BattlEye and others). Mods are for single-player games only.
- **The mod DLL and `injector.exe` make no network connections.** The app only talks to the services listed under [Network](#network).
- **Nothing starts with Windows.** There are no services, scheduled tasks, Run registry keys or browser extensions. Uninstalling from Windows Settings removes it.

## Release v0.3.5
The release is on GitHub: <https://github.com/DoctorL1n/ModDeck/releases/tag/v0.3.5>. It was built from the commit tagged `v0.3.5`.

| File | What it is | SHA-256 | VirusTotal |
|---|---|---|---|
| `ModDeck-Setup-0.3.5.exe` | Installer (NSIS, built by electron-builder, not code-signed) | `2cb19d9ec5b1117d74cc3b31aa6368e8ec85591aba55bc5a586ed62131b5fa7e` | [report](https://www.virustotal.com/gui/file/2cb19d9ec5b1117d74cc3b31aa6368e8ec85591aba55bc5a586ed62131b5fa7e) |
| `injector.exe` | The DLL injector. The installer puts it in `resources\bin\` | `961d77c9c2ca8ffd5b8ee7ad901d1f2d5a2eff20502ada465852b72eeba7ac2d` | [report](https://www.virustotal.com/gui/file/961d77c9c2ca8ffd5b8ee7ad901d1f2d5a2eff20502ada465852b72eeba7ac2d) |
| `InHeatMod.dll` | The IN HEAT: Lustful Nights mod. The installer puts it in `resources\mods\in-heat\bin\` | `8598c562f5fe842ddaa3c1bd3b730a54aa5e44e0a8f99ec1e4c139d5c1919a48` | [report](https://www.virustotal.com/gui/file/8598c562f5fe842ddaa3c1bd3b730a54aa5e44e0a8f99ec1e4c139d5c1919a48) |
| `SpdhMod.dll` | The Sex-Pop Demon Hunters mod. The installer puts it in `resources\mods\spdh\bin\` | `c00ec0df1de9230895e4d7ee2009e836333580c12e9bc09cc40e020f1048b3bb` | [report](https://www.virustotal.com/gui/file/c00ec0df1de9230895e4d7ee2009e836333580c12e9bc09cc40e020f1048b3bb) |
| `SquirtGameMod.dll` | The SQUIRT GAME mod. The installer puts it in `resources\mods\squirt-game\bin\` | `483df9c66fa2fd509c1247ea82ec49eb2a968e9ac38226fbd0b350b8449ab6b5` | [report](https://www.virustotal.com/gui/file/483df9c66fa2fd509c1247ea82ec49eb2a968e9ac38226fbd0b350b8449ab6b5) |
| `ModDeck.exe` | Electron's app executable, installed to `%LOCALAPPDATA%\Programs\ModDeck\` | `dfc901e39e642be5785bd68f25b5d25bac5292f07a7f1d2800d91ca5b31b3e0f` | [report](https://www.virustotal.com/gui/file/dfc901e39e642be5785bd68f25b5d25bac5292f07a7f1d2800d91ca5b31b3e0f) |

`injector.exe` and the three mod DLLs are also attached to the release as separate files. Scanners see them directly that way, instead of inside the installer's compressed archive. `SHA256SUMS.txt` on the release holds the same hashes.

To check a file, run this in PowerShell and compare the hash with the table:

```powershell
Get-FileHash .\ModDeck-Setup-0.3.5.exe -Algorithm SHA256
```

You can also look inside the installer without running it. Open it in 7-Zip, then open `$PLUGINSDIR\app-64.7z`; the program files are in that archive. To read the app's JavaScript, unpack `resources\app.asar`:

```powershell
npx @electron/asar extract app.asar app-src
```

### What antivirus may report
- **`injector.exe`**: a generic heuristic detection is possible, such as `HackTool`, `Injector`, `RiskTool` or `Generic`/`ML`. It comes from the API pattern below, not from a known malware signature.
- **The installer**: some scanners flag unsigned NSIS installers, or report the detection of `injector.exe` inside them.
- **`InHeatMod.dll`**: it hooks Direct3D `Present` with MinHook to draw its menu, as overlays do. Heuristic scanners sometimes flag hooking libraries.
- **`SpdhMod.dll`**: it draws its menu the same way. It also overwrites the first bytes of five of the game's own compiled C# methods with a jump into the mod, so the mod's code runs on the game's main thread ([`native/spdh/src/jithook.cpp`](native/spdh/src/jithook.cpp)). This happens only inside the game's process, but changing code in memory (`VirtualProtect` with execute rights) is a pattern heuristic scanners watch for.
- **`SquirtGameMod.dll`** (from v0.3.5): the same as `SpdhMod.dll`. It draws its menu the same way and overwrites the first bytes of four of the game's compiled C# methods with a jump into the mod ([`native/squirt-game/src/jithook.cpp`](native/squirt-game/src/jithook.cpp)).

### Changes since v0.3.4
- **A new mod for SQUIRT GAME.** `SquirtGameMod.dll` is new in the installer and on the release (source in [`native/squirt-game/src/`](native/squirt-game/src), features in [`mods/squirt-game/mod.json`](mods/squirt-game/mod.json)). It's built like the Sex-Pop Demon Hunters mod: the same menu, the Unity Mono API, and hooks on four of the game's compiled C# methods. It makes no network connections. [docs/HOW-IT-WORKS.md](docs/HOW-IT-WORKS.md#what-the-squirt-game-mod-dll-does) lists what it does and the files it writes.
- **IN HEAT mod 0.3.1 and Sex-Pop Demon Hunters mod 0.1.1**, with fixes found while testing the new mod, which shares their code. Both mods now ask Unity which graphics API the game uses (`SystemInfo.graphicsDeviceType`), and a plain click on the menu no longer saves its position. While its menu is open, the Sex-Pop Demon Hunters mod turns off the game's UI input module (`Behaviour.enabled = false`), so a click on the menu can't press a game button when the menu closes.
- **The app** changed only its version and the "What's new" text ([`src/shared/changelog.ts`](src/shared/changelog.ts)). No new permissions; the only new files are the SQUIRT GAME mod's DLL and `mod.json`. `injector.exe` was rebuilt from unchanged source (`git diff v0.3.4 v0.3.5 -- native/injector/` is empty). Its hash still changed, because MSVC writes timestamps into its output.

### Older releases
| Release | File | SHA-256 |
|---|---|---|
| [v0.3.4](https://github.com/DoctorL1n/ModDeck/releases/tag/v0.3.4) | `ModDeck-Setup-0.3.4.exe` | [`fdb831ff363b8cc3919fe1cd43d430107494d1815ee6b33b8bc17a562354cbbc`](https://www.virustotal.com/gui/file/fdb831ff363b8cc3919fe1cd43d430107494d1815ee6b33b8bc17a562354cbbc) |
| v0.3.4 | `injector.exe` | [`303693698722214152565e53eda22a6a42a21b14b049d00a076953ad0d95da05`](https://www.virustotal.com/gui/file/303693698722214152565e53eda22a6a42a21b14b049d00a076953ad0d95da05) |
| v0.3.4 | `InHeatMod.dll` | [`362f7e9ac0f8bf6719b407ce5bebf39e5ca2befe46dee35a5770c63f55666a07`](https://www.virustotal.com/gui/file/362f7e9ac0f8bf6719b407ce5bebf39e5ca2befe46dee35a5770c63f55666a07) |
| v0.3.4 | `SpdhMod.dll` | [`3f7c2178d94e524aa9bf1c7beccee559a600488338e6723eb846060cc5c36549`](https://www.virustotal.com/gui/file/3f7c2178d94e524aa9bf1c7beccee559a600488338e6723eb846060cc5c36549) |
| v0.3.4 | `ModDeck.exe` | [`11ee5a36ec9f9989090556ffe0adbe44dfb023d8a37f5c0d628fe32d8979fa1a`](https://www.virustotal.com/gui/file/11ee5a36ec9f9989090556ffe0adbe44dfb023d8a37f5c0d628fe32d8979fa1a) |
| [v0.3.3](https://github.com/DoctorL1n/ModDeck/releases/tag/v0.3.3) | `ModDeck-Setup-0.3.3.exe` | [`de05cce745c5c8fd9b56ab26330a04b18ce5a2d64ccf06b29c74b3a7af057ebc`](https://www.virustotal.com/gui/file/de05cce745c5c8fd9b56ab26330a04b18ce5a2d64ccf06b29c74b3a7af057ebc) |
| v0.3.3 | `injector.exe` | [`8fc3b9a4609522e4218bb9558de0643b793255343ce5932c540424a99c919e72`](https://www.virustotal.com/gui/file/8fc3b9a4609522e4218bb9558de0643b793255343ce5932c540424a99c919e72) |
| v0.3.3 | `InHeatMod.dll` | [`fa09acaebf5d9c574343a442a7f317a101dabb335ab186ab8ebff2de240b7ffa`](https://www.virustotal.com/gui/file/fa09acaebf5d9c574343a442a7f317a101dabb335ab186ab8ebff2de240b7ffa) |
| v0.3.3 | `SpdhMod.dll` | [`2ae40b13bb820286907c94a68dc4e27319f495c99282493cd88672bcb367f513`](https://www.virustotal.com/gui/file/2ae40b13bb820286907c94a68dc4e27319f495c99282493cd88672bcb367f513) |
| v0.3.3 | `ModDeck.exe` | [`b6417181d94b8695eb5deeb9bb1806ac5217a6829f0746af36b99e753fb5a300`](https://www.virustotal.com/gui/file/b6417181d94b8695eb5deeb9bb1806ac5217a6829f0746af36b99e753fb5a300) |
| [v0.3.2](https://github.com/DoctorL1n/ModDeck/releases/tag/v0.3.2) | `ModDeck-Setup-0.3.2.exe` | [`5546470cb9d5ee0a2f63a3a0864fc894b9ef2458c6751e369233428726b17370`](https://www.virustotal.com/gui/file/5546470cb9d5ee0a2f63a3a0864fc894b9ef2458c6751e369233428726b17370) |
| v0.3.2 | `injector.exe` | [`b2ab9243c0d558dddcc0f96ba7b7acfa6389d07d6c0f79c52b7f45d508697dd3`](https://www.virustotal.com/gui/file/b2ab9243c0d558dddcc0f96ba7b7acfa6389d07d6c0f79c52b7f45d508697dd3) |
| v0.3.2 | `InHeatMod.dll` | [`deb9eabc196f486e228b5fe7e76acd1c15f5d7caa90f1578c71f0629d52eb275`](https://www.virustotal.com/gui/file/deb9eabc196f486e228b5fe7e76acd1c15f5d7caa90f1578c71f0629d52eb275) |
| v0.3.2 | `SpdhMod.dll` | [`6b3b82ed92d140b8434c8d5d1637b9749fb1315aaa3ada8e25083745ee125b53`](https://www.virustotal.com/gui/file/6b3b82ed92d140b8434c8d5d1637b9749fb1315aaa3ada8e25083745ee125b53) |
| v0.3.2 | `ModDeck.exe` | [`dea165c99b57a424f6722f9b4d28281815c549f55a4ddaf15750cbc9c6e501b9`](https://www.virustotal.com/gui/file/dea165c99b57a424f6722f9b4d28281815c549f55a4ddaf15750cbc9c6e501b9) |
| [v0.3.1](https://github.com/DoctorL1n/ModDeck/releases/tag/v0.3.1) | `ModDeck-Setup-0.3.1.exe` | [`7721e2cb3ed39f15bf56b5d4848398cf72357b5e9b04fbf91280b3cea964e299`](https://www.virustotal.com/gui/file/7721e2cb3ed39f15bf56b5d4848398cf72357b5e9b04fbf91280b3cea964e299) |
| v0.3.1 | `injector.exe` | [`bb36971cecf9a7031b787839deb4783eb4e7e5084be91f345ecb92c23251ef00`](https://www.virustotal.com/gui/file/bb36971cecf9a7031b787839deb4783eb4e7e5084be91f345ecb92c23251ef00) |
| v0.3.1 | `InHeatMod.dll` | [`ddc9f6cd17736e4b42dc5f9fd32c13ec4a6df1a28ac481bd4840c335d62d4a7d`](https://www.virustotal.com/gui/file/ddc9f6cd17736e4b42dc5f9fd32c13ec4a6df1a28ac481bd4840c335d62d4a7d) |
| v0.3.1 | `SpdhMod.dll` | [`5a2a037ee36d0ed4c8afd5c9ee3d6a0cc65dee1cb17a378ebb29ab3eb1bf5206`](https://www.virustotal.com/gui/file/5a2a037ee36d0ed4c8afd5c9ee3d6a0cc65dee1cb17a378ebb29ab3eb1bf5206) |
| v0.3.1 | `ModDeck.exe` | [`3fc31ec42f2c8b41638719939c20e597b81751d508872cca3f6fea9b5ff08feb`](https://www.virustotal.com/gui/file/3fc31ec42f2c8b41638719939c20e597b81751d508872cca3f6fea9b5ff08feb) |
| [v0.3.0](https://github.com/DoctorL1n/ModDeck/releases/tag/v0.3.0) | `ModDeck-Setup-0.3.0.exe` | [`7d86275b0ef254a3abe97346751cde3133731ca79604a021e1e7de58677df055`](https://www.virustotal.com/gui/file/7d86275b0ef254a3abe97346751cde3133731ca79604a021e1e7de58677df055) |
| v0.3.0 | `injector.exe` | [`8192915398738416399ebbf8d6b5602d29cb7080de9eadc4200fa813ca7bb54f`](https://www.virustotal.com/gui/file/8192915398738416399ebbf8d6b5602d29cb7080de9eadc4200fa813ca7bb54f) |
| v0.3.0 | `InHeatMod.dll` | [`fbbf39283c4edaad35e31517a28e61a5aa25476451cbe47c14b72aa7d3285366`](https://www.virustotal.com/gui/file/fbbf39283c4edaad35e31517a28e61a5aa25476451cbe47c14b72aa7d3285366) |
| v0.3.0 | `SpdhMod.dll` | [`6e1aef5d21279b5a976e523e330d119d0393db9edab7253885c581aa12080671`](https://www.virustotal.com/gui/file/6e1aef5d21279b5a976e523e330d119d0393db9edab7253885c581aa12080671) |
| v0.3.0 | `ModDeck.exe` | [`6649d6f3b510288980bdda26db26db1e52351bf728397bdd2682a43213e4b2e1`](https://www.virustotal.com/gui/file/6649d6f3b510288980bdda26db26db1e52351bf728397bdd2682a43213e4b2e1) |
| [v0.2.2](https://github.com/DoctorL1n/ModDeck/releases/tag/v0.2.2) | `ModDeck-Setup-0.2.2.exe` | [`d2fdf3ce2a0f44ed6aa59d3a0727b3ba6085367fe1c0a07fd59dd007b6cf0cb2`](https://www.virustotal.com/gui/file/d2fdf3ce2a0f44ed6aa59d3a0727b3ba6085367fe1c0a07fd59dd007b6cf0cb2) |
| v0.2.2 | `injector.exe` | [`9e07ddd3f713b2781016b388429bd9d1ea8ac72140d054329983b7522cdfefaa`](https://www.virustotal.com/gui/file/9e07ddd3f713b2781016b388429bd9d1ea8ac72140d054329983b7522cdfefaa) |
| v0.2.2 | `InHeatMod.dll` | [`ec7f3b0ba95ca3b91b6a34bddd3e74cd8da5793e75cc042a9a025dd413ebf58d`](https://www.virustotal.com/gui/file/ec7f3b0ba95ca3b91b6a34bddd3e74cd8da5793e75cc042a9a025dd413ebf58d) |
| v0.2.2 | `SpdhMod.dll` | [`f8761370d6fe12ae592d89ef86f059def8ac9f98917ca247826aab3167dfe432`](https://www.virustotal.com/gui/file/f8761370d6fe12ae592d89ef86f059def8ac9f98917ca247826aab3167dfe432) |
| v0.2.2 | `ModDeck.exe` | [`89804af303cb3aeb4573fd98a22dbb3e42d7ddf05e032f98b2267acc97dd2150`](https://www.virustotal.com/gui/file/89804af303cb3aeb4573fd98a22dbb3e42d7ddf05e032f98b2267acc97dd2150) |
| [v0.2.1](https://github.com/DoctorL1n/ModDeck/releases/tag/v0.2.1) | `ModDeck-Setup-0.2.1.exe` | [`4f94af059bc6eeeac95bcf44fb80798f3e77127500e77b360cbc27520cbb0d80`](https://www.virustotal.com/gui/file/4f94af059bc6eeeac95bcf44fb80798f3e77127500e77b360cbc27520cbb0d80) |
| v0.2.1 | `injector.exe` | [`ae8eae2b7b5b3b10b6df7068463cbad32e812e733424943e2052fda4256d8807`](https://www.virustotal.com/gui/file/ae8eae2b7b5b3b10b6df7068463cbad32e812e733424943e2052fda4256d8807) |
| v0.2.1 | `InHeatMod.dll` | [`d2ed311285dfeb480a3ff551a9a831ec4e20f0a01bd3b395e1e4e39c971a019d`](https://www.virustotal.com/gui/file/d2ed311285dfeb480a3ff551a9a831ec4e20f0a01bd3b395e1e4e39c971a019d) |
| v0.2.1 | `ModDeck.exe` | [`0202de9aa4f7248ac4f99745c7e45e7028a3fe3185fba519792173abbe746082`](https://www.virustotal.com/gui/file/0202de9aa4f7248ac4f99745c7e45e7028a3fe3185fba519792173abbe746082) |
| [v0.2.0](https://github.com/DoctorL1n/ModDeck/releases/tag/v0.2.0) | `ModDeck-Setup-0.2.0.exe` | `57f7a41498d538ec6583a772818cb58521130ef722e427b7d1a23e3cc0009c65` |
| v0.2.0 | `injector.exe` | `129434f4eb29b92e87c27054a82040452fd849e80d2897a85041d7e5290b4cfc` |
| v0.2.0 | `InHeatMod.dll` | `13bc60cafdef7d9a284bc3288f9a2c8dc2c6a29270bd039f856c4ac369745342` |
| v0.2.0 | `ModDeck.exe` | `e58e10e9764ed2e06272350d79e8861abbbf4a260905cc6a76cd2e1fae3d606e` |

## Where to read the code

| What to check | File | What you'll find |
|---|---|---|
| The injection | [`native/injector/injector.cpp`](native/injector/injector.cpp) (306 lines) | Finds the game by process name and waits until the game has loaded its script runtime (`GameAssembly.dll` or `mono-2.0-bdwgc.dll`). Then it calls `OpenProcess` → `VirtualAllocEx` → `WriteProcessMemory` (only the DLL's path) → `CreateRemoteThread(LoadLibraryW)`, and frees the memory. The `windows` command (v0.3.3+) only lists window titles. Output is JSON lines for the app. |
| Following a Steam launch (v0.3.3+) | [`src/main/steamLaunch.ts`](src/main/steamLaunch.ts) | Reads new lines of Steam's `logs\console_log.txt` and, while Steam waits for the player, the titles of Steam's windows, to notice a cancelled launch. Reads only. |
| Which DLL is loaded | [`src/main/mods.ts`](src/main/mods.ts), [`src/main/injector.ts`](src/main/injector.ts) | The app passes a DLL from its own `resources\mods\<id>\bin\` folder, named in that mod's `mod.json`. From v0.3.0 it can instead pass a newer signed release from `%LOCALAPPDATA%\ModDeck\mods\<id>\<version>\`, after checking its SHA-256 again. |
| Mod updates (v0.3.0+) | [`src/main/remote/`](src/main/remote) | `release.ts` checks the Ed25519 signature and the record's fields. `store.ts` downloads from GitHub only, enforces the signed size and checks the SHA-256. `catalog.ts` reads the release list from Supabase. |
| Anti-cheat refusal | [`src/main/scanner/analyze.ts`](src/main/scanner/analyze.ts), [`src/main/injector.ts`](src/main/injector.ts) | `analyze.ts` looks for VAC, EasyAntiCheat, BattlEye and other anti-cheat files in the game folder. `injector.ts` refuses to load a mod into any game where it found one. |
| What the mod does | [`native/in-heat/src/`](native/in-heat/src) | `render.cpp`: Direct3D 11/12 overlay with Dear ImGui. `game.cpp`: game changes through the Unity IL2CPP API, run on the game's main thread. `menu.cpp`: the menu. `dllmain.cpp`: startup. `common.cpp`: log and settings files. |
| What the Sex-Pop Demon Hunters mod does | [`native/spdh/src/`](native/spdh/src) | The same layout, with `mono.cpp` (the Unity Mono API) in place of IL2CPP, and `jithook.cpp`, which hooks the game's compiled C# methods inside the game's own process. |
| What the SQUIRT GAME mod does (v0.3.5+) | [`native/squirt-game/src/`](native/squirt-game/src) | The same layout as the Sex-Pop Demon Hunters mod. `minigames.cpp` holds what Win, Autoplay and No fail do in each of the game's six minigames. |
| Auto-update | [`src/main/updater.ts`](src/main/updater.ts) | Reads `latest.yml` from this repository's GitHub Releases. It downloads the installer named there and runs it only if its SHA-512 matches. |
| Online rules | [`supabase/schema.sql`](supabase/schema.sql) | The database tables and row-level security rules. Only the public "publishable" key is in the app. |
| What gets installed | [`package.json`](package.json) → `build` | electron-builder config: the app, `injector.exe` and the `mods` folder. No other programs or drivers. |

Quick checks you can run on the source:

```powershell
# No networking, process-launch or persistence APIs in the native code (prints nothing):
Select-String -Path native\injector\*.cpp, native\in-heat\src\*.cpp, native\spdh\src\*.cpp, native\squirt-game\src\*.cpp -Pattern 'WinHttp|wininet|InternetOpen|URLDownload|WSAStartup|socket\(|RegSetValue|RegCreateKey|CreateService|CreateProcess|ShellExecute|WinExec'

# Every remote-process call is in injector.cpp:
Select-String -Path native\injector\injector.cpp -Pattern 'OpenProcess|VirtualAllocEx|WriteProcessMemory|CreateRemoteThread'
```

## Files ModDeck writes
- App settings, login session and downloaded game artwork (`art-cache\`): `%APPDATA%\ModDeck\` (Electron's user data folder).
- Mod logs and settings: `%LOCALAPPDATA%\ModDeck\InHeatMod\InHeatMod.log`, `%LOCALAPPDATA%\ModDeck\SpdhMod\SpdhMod.log` and `%LOCALAPPDATA%\ModDeck\SquirtGameMod\SquirtGameMod.log`, each with a `settings.ini`.
- Graphics API note for the app: `%LOCALAPPDATA%\ModDeck\status\<process id>.json`.
- Downloaded updates: `%TEMP%\moddeck-update\`.
- Downloaded mod releases (v0.3.0+): `%LOCALAPPDATA%\ModDeck\mods\<id>\<version>\`. The saved release list and news: `%APPDATA%\ModDeck\remote-catalog.json`.
- Before any mod button changes a game save ("Unlock all", "Reset"), the IN HEAT mod copies the save files to `<game save folder>\ModDeck-backups\<date>`. Before the first stat or item change, the Sex-Pop Demon Hunters mod copies them to `%LOCALAPPDATA%\ModDeck\SpdhMod\backups\save-<date>\`. Before the first hearts or score change, the SQUIRT GAME mod copies them to `%LOCALAPPDATA%\ModDeck\SquirtGameMod\backups\save-<date>\`.

## Network
There's no tracking or analytics. Only the Electron app uses the network:

| Host | Why |
|---|---|
| `*.supabase.co` | Optional Discord login, mod status, bug reports, mod requests, and (v0.3.0+) the list of mod releases and news |
| `discord.com` | Discord's login page. It opens in the user's web browser, only when they click "Sign in" |
| `cdn.discordapp.com` | Discord avatars of signed-in users |
| `api.steampowered.com`, `store.steampowered.com`, `shared.cloudflare.steamstatic.com`, `shared.steamstatic.com`, `shared.akamai.steamstatic.com` | Game names, artwork and store search |
| `github.com/DoctorL1n/ModDeck/releases` | Update check and download |
| `github.com/DoctorL1n/ModDeck-mods/releases`, `objects.githubusercontent.com`, `release-assets.githubusercontent.com` | Signed mod updates (v0.3.0+), only when a newer mod release is published and the user loads that mod |
| `127.0.0.1:47321` | Local redirect target for the Discord login, open only while a login is in progress |

## Build it yourself
Requirements:
- Windows 10/11 x64
- Node.js 22+
- Visual Studio 2022 Build Tools with "Desktop development with C++"

```powershell
git clone https://github.com/DoctorL1n/ModDeck
cd ModDeck
git checkout v0.3.5
npm ci
npm run dist
```

The installer is written to `dist\`. MSVC and Electron put timestamps in their output, so your build won't be byte-for-byte identical to the release. It contains the same code.

Third-party code in `native/third_party/`:
- Dear ImGui 1.93.1 (MIT). The upstream `examples` folder is left out, because it ships prebuilt GLFW libraries that aren't used.
- MinHook 1.3.4 (BSD 2-Clause), unmodified.

## Questions
Open an issue: <https://github.com/DoctorL1n/ModDeck/issues>
