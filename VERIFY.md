# Verifying ModDeck (for Nexus Mods and other reviewers)

This page is for anyone who reviews a ModDeck download for malware, such as a Nexus Mods file moderator. It lists:
- what each release file is;
- the release files' hashes and VirusTotal reports;
- why some antivirus products flag one file;
- where in this repository to read the code for each part.

For a longer description of the app, see [docs/HOW-IT-WORKS.md](docs/HOW-IT-WORKS.md).

## Short version
- **ModDeck** is a mod loader for single-player Windows games, built with Electron. It finds installed games and loads a mod DLL into one game the user picks.
- **The source code is complete** and matches the release. Nothing is obfuscated, packed or downloaded at runtime. The Electron app code is a plain `app.asar` archive, so it can be unpacked and compared with `src/`.
- **`injector.exe`** uses the standard `CreateRemoteThread` + `LoadLibraryW` DLL injection method. Trainers and many mod loaders use the same method, so some antivirus products detect it as a generic "injector" or "hacktool". It opens only the game process ModDeck names, never runs on its own, and has no network code.
- **ModDeck refuses games with anti-cheat** (VAC, EasyAntiCheat, BattlEye and others). Mods are for single-player games only.
- **The mod DLL and `injector.exe` make no network connections.** The app only talks to the services listed under [Network](#network).
- **Nothing starts with Windows.** There are no services, scheduled tasks, Run registry keys or browser extensions. Uninstalling from Windows Settings removes it.

## Release v0.2.1
The release is on GitHub: <https://github.com/DoctorL1n/ModDeck/releases/tag/v0.2.1>. It was built from the commit tagged `v0.2.1`.

| File | What it is | SHA-256 | VirusTotal |
|---|---|---|---|
| `ModDeck-Setup-0.2.1.exe` | Installer (NSIS, built by electron-builder, not code-signed) | `4f94af059bc6eeeac95bcf44fb80798f3e77127500e77b360cbc27520cbb0d80` | [report](https://www.virustotal.com/gui/file/4f94af059bc6eeeac95bcf44fb80798f3e77127500e77b360cbc27520cbb0d80) |
| `injector.exe` | The DLL injector. The installer puts it in `resources\bin\` | `ae8eae2b7b5b3b10b6df7068463cbad32e812e733424943e2052fda4256d8807` | [report](https://www.virustotal.com/gui/file/ae8eae2b7b5b3b10b6df7068463cbad32e812e733424943e2052fda4256d8807) |
| `InHeatMod.dll` | The IN HEAT: Lustful Nights mod. The installer puts it in `resources\mods\in-heat\bin\` | `d2ed311285dfeb480a3ff551a9a831ec4e20f0a01bd3b395e1e4e39c971a019d` | [report](https://www.virustotal.com/gui/file/d2ed311285dfeb480a3ff551a9a831ec4e20f0a01bd3b395e1e4e39c971a019d) |
| `ModDeck.exe` | Electron's app executable, installed to `%LOCALAPPDATA%\Programs\ModDeck\` | `0202de9aa4f7248ac4f99745c7e45e7028a3fe3185fba519792173abbe746082` | [report](https://www.virustotal.com/gui/file/0202de9aa4f7248ac4f99745c7e45e7028a3fe3185fba519792173abbe746082) |

`injector.exe` and `InHeatMod.dll` are also attached to the release as separate files. Scanners see them directly that way, instead of inside the installer's compressed archive. `SHA256SUMS.txt` on the release holds the same hashes.

To check a file, run this in PowerShell and compare the hash with the table:

```powershell
Get-FileHash .\ModDeck-Setup-0.2.1.exe -Algorithm SHA256
```

You can also look inside the installer without running it. Open it in 7-Zip, then open `$PLUGINSDIR\app-64.7z`; the program files are in that archive. To read the app's JavaScript, unpack `resources\app.asar`:

```powershell
npx @electron/asar extract app.asar app-src
```

### What antivirus may report
- **`injector.exe`**: a generic heuristic detection is possible, such as `HackTool`, `Injector`, `RiskTool` or `Generic`/`ML`. It comes from the API pattern below, not from a known malware signature.
- **The installer**: some scanners flag unsigned NSIS installers, or report the detection of `injector.exe` inside them.
- **`InHeatMod.dll`**: it hooks Direct3D `Present` with MinHook to draw its menu, as overlays do. Heuristic scanners sometimes flag hooking libraries.

### Changes since v0.2.0
- The app now opens on a welcome screen where the player signs in with Discord or continues as a guest ([`src/renderer/src/components/Welcome.tsx`](src/renderer/src/components/Welcome.tsx)).
- The native code (`native/`) didn't change. `injector.exe` and `InHeatMod.dll` were rebuilt from the same source. Their hashes still changed, because MSVC writes timestamps into its output.

### Older releases
| Release | File | SHA-256 |
|---|---|---|
| [v0.2.0](https://github.com/DoctorL1n/ModDeck/releases/tag/v0.2.0) | `ModDeck-Setup-0.2.0.exe` | `57f7a41498d538ec6583a772818cb58521130ef722e427b7d1a23e3cc0009c65` |
| v0.2.0 | `injector.exe` | `129434f4eb29b92e87c27054a82040452fd849e80d2897a85041d7e5290b4cfc` |
| v0.2.0 | `InHeatMod.dll` | `13bc60cafdef7d9a284bc3288f9a2c8dc2c6a29270bd039f856c4ac369745342` |
| v0.2.0 | `ModDeck.exe` | `e58e10e9764ed2e06272350d79e8861abbbf4a260905cc6a76cd2e1fae3d606e` |

## Where to read the code

| What to check | File | What you'll find |
|---|---|---|
| The injection | [`native/injector/injector.cpp`](native/injector/injector.cpp) (260 lines) | Finds the game by process name and waits until the game has loaded `GameAssembly.dll`. Then it calls `OpenProcess` → `VirtualAllocEx` → `WriteProcessMemory` (only the DLL's path) → `CreateRemoteThread(LoadLibraryW)`, and frees the memory. Output is JSON lines for the app. |
| Which DLL is loaded | [`src/main/mods.ts`](src/main/mods.ts), [`src/main/injector.ts`](src/main/injector.ts) | The app only passes a DLL from its own `resources\mods\<id>\bin\` folder, named in that mod's `mod.json`. |
| Anti-cheat refusal | [`src/main/scanner/analyze.ts`](src/main/scanner/analyze.ts), [`src/main/injector.ts`](src/main/injector.ts) | `analyze.ts` looks for VAC, EasyAntiCheat, BattlEye and other anti-cheat files in the game folder. `injector.ts` refuses to load a mod into any game where it found one. |
| What the mod does | [`native/in-heat/src/`](native/in-heat/src) | `render.cpp`: Direct3D 11/12 overlay with Dear ImGui. `game.cpp`: game changes through the Unity IL2CPP API, run on the game's main thread. `menu.cpp`: the menu. `dllmain.cpp`: startup. `common.cpp`: log and settings files. |
| Auto-update | [`src/main/updater.ts`](src/main/updater.ts) | Reads `latest.yml` from this repository's GitHub Releases. It downloads the installer named there and runs it only if its SHA-512 matches. |
| Online rules | [`supabase/schema.sql`](supabase/schema.sql) | The database tables and row-level security rules. Only the public "publishable" key is in the app. |
| What gets installed | [`package.json`](package.json) → `build` | electron-builder config: the app, `injector.exe` and the `mods` folder. No other programs or drivers. |

Quick checks you can run on the source:

```powershell
# No networking, process-launch or persistence APIs in the native code (prints nothing):
Select-String -Path native\injector\*.cpp, native\in-heat\src\*.cpp -Pattern 'WinHttp|wininet|InternetOpen|URLDownload|WSAStartup|socket\(|RegSetValue|RegCreateKey|CreateService|CreateProcess|ShellExecute|WinExec'

# Every remote-process call is in injector.cpp:
Select-String -Path native\injector\injector.cpp -Pattern 'OpenProcess|VirtualAllocEx|WriteProcessMemory|CreateRemoteThread'
```

## Files ModDeck writes
- App settings and login session: `%APPDATA%\ModDeck\` (Electron's user data folder).
- Mod log and settings: `%LOCALAPPDATA%\ModDeck\InHeatMod\InHeatMod.log` and `settings.ini`.
- Graphics API note for the app: `%LOCALAPPDATA%\ModDeck\status\<process id>.json`.
- Downloaded updates: `%TEMP%\moddeck-update\`.
- Before any mod button changes a game save ("Unlock all", "Reset"), the mod copies the save files to `<game save folder>\ModDeck-backups\<date>`.

## Network
There's no tracking or analytics. Only the Electron app uses the network:

| Host | Why |
|---|---|
| `*.supabase.co` | Optional Discord login, mod status, bug reports and mod requests |
| `discord.com` | Discord's login page. It opens in the user's web browser, only when they click "Sign in" |
| `cdn.discordapp.com` | Discord avatars of signed-in users |
| `api.steampowered.com`, `store.steampowered.com`, `shared.cloudflare.steamstatic.com` | Game names, artwork and store search |
| `github.com/DoctorL1n/ModDeck/releases` | Update check and download |
| `127.0.0.1:47321` | Local redirect target for the Discord login, open only while a login is in progress |

## Build it yourself
Requirements:
- Windows 10/11 x64
- Node.js 22+
- Visual Studio 2022 Build Tools with "Desktop development with C++"

```powershell
git clone https://github.com/DoctorL1n/ModDeck
cd ModDeck
git checkout v0.2.1
npm ci
npm run dist
```

The installer is written to `dist\`. MSVC and Electron put timestamps in their output, so your build won't be byte-for-byte identical to the release. It contains the same code.

Third-party code in `native/third_party/`:
- Dear ImGui 1.93.1 (MIT). The upstream `examples` folder is left out, because it ships prebuilt GLFW libraries that aren't used.
- MinHook 1.3.4 (BSD 2-Clause), unmodified.

## Questions
Open an issue: <https://github.com/DoctorL1n/ModDeck/issues>
