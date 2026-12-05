# Remote mod updates and news

From ModDeck 0.3.0, a mod can be updated without a new ModDeck release, and the owner can post news that every player sees. This page explains how that works and how to publish.

## How it works

```
Owner's PC                                 GitHub: DoctorL1n/ModDeck-mods        Supabase
──────────                                 ──────────────────────────────        ────────
npm run build:spdh  → mods/spdh/bin/SpdhMod.dll
node scripts/publish-mod.cjs spdh
  signs the release with the owner's key
  → release/mods/spdh-v0.1.1/
      SpdhMod.dll, release.json
                                     upload ─→ release "spdh-v0.1.1"
                                               with SpdhMod.dll
Owner Panel → Releases → Import release.json
  ModDeck checks the signature, downloads
  the DLL from GitHub and checks its hash          ──────────────────────────────→ mod_releases row
  Publish                                                                         catalog_state.revision + 1

Every player's ModDeck (at startup, every 30 minutes, on Rescan, or "Check now" in the bell)
  1. reads catalog_state.revision (one tiny request); if it changed:
  2. reads the published and revoked releases and the published news
  3. checks every release's signature; a release that fails is ignored
  4. on Load, downloads the DLL from GitHub (once), checks size and SHA-256, then loads it
```

- **Mod files** are on GitHub Releases in the public repository `DoctorL1n/ModDeck-mods`. GitHub has no bandwidth limit for release files, so downloads cost nothing.
- **Supabase** holds only the list of releases (`mod_releases`), the news (`changelog_entries`) and a revision number (`catalog_state`), a few kilobytes in all. A player whose revision hasn't changed makes one small request per check.
- **The installer's own mods still work.** ModDeck uses the newer of the installer's copy and the newest published release. With no releases at all, it behaves like 0.2.x.

### What players see
- The game page shows **"Download: 1.2 MB on first load"** when the version ModDeck will use isn't on the PC yet.
- The Load button shows **DOWNLOADING…** and a "Downloading" step with progress before the usual steps.
- Each check updates the mod list (version, features, changelog) without a restart.
- The **bell** in the title bar lists news, with a badge for entries the player hasn't opened. A new entry also shows a short notice once. On a fresh install, nothing is announced; the badge shows the entries.
- Offline: ModDeck uses its saved copy of the list (`remote-catalog.json`) and any DLL it already downloaded. A failed download falls back to the newest copy the player already has, and says so.

### Where files go on a player's PC
- Downloaded DLLs: `%LOCALAPPDATA%\ModDeck\mods\<mod id>\<version>\<dll>`. ModDeck keeps the version in use and one older published version, and deletes the rest.
- Saved list: `%APPDATA%\ModDeck\remote-catalog.json`. Its signatures are checked again each time it's read.
- Seen news: the app's local storage, on that PC only.

## Security

| Threat | Why it doesn't work |
|---|---|
| Someone changes the DLL on GitHub | The signed record holds the DLL's SHA-256 and size. ModDeck checks both after the download and again before every load. A file that doesn't match is deleted and never loaded. |
| Someone writes to the database | Row-level security lets only the owner (`private.is_owner()`) add or change releases and news. Players use only the public "publishable" key. Even with database access, a new release needs the owner's signature, which is checked in the app. |
| A release points somewhere else | The record's download URL must be `https://github.com/DoctorL1n/ModDeck-mods/releases/download/<mod id>-v<version>/<dll>`. Both the database (a `CHECK` rule) and the app refuse anything else. After GitHub's redirect, the file is read only if it comes from GitHub's own download hosts over HTTPS. |
| A release changes after it's added | A database trigger refuses any change to a release's file fields. Publish, unpublish and revoke are the only changes. |
| A huge or endless download | The size in the signed record is enforced while downloading (50 MB at most). |
| News with HTML or scripts | News is shown as plain text, never as HTML. The window's Content Security Policy also blocks scripts from anywhere else. |

What someone with database access *could* do: hide releases or news, or publish again an older release the owner signed. They can't make ModDeck load a file the owner didn't sign.

The record also carries the mod's `mod.json` (features, process name, DLL name, changelog). ModDeck keeps only the known fields, and the DLL name and process name must be plain file names.

### The signing key
- **Private key**: `%USERPROFILE%\.moddeck\mod-signing-key.pem`, on the owner's PC only. It's never committed, uploaded or put in the app. **Back it up** (a password manager or a USB stick). Without it, new releases need a new key and a ModDeck release that trusts it.
- **Public key**: `MOD_SIGNING_KEYS` in `src/shared/constants.ts`, built into the app.
- **Fingerprint**: `821e ab8e 3df6 296f` (the first 16 hex characters of the SHA-256 of the public key). `node scripts/mod-keygen.cjs` prints it.
- **Algorithm**: Ed25519 over the exact bytes of the `record` text in `release.json`.

If the key is lost or leaked:
1. Run `node scripts/mod-keygen.cjs <new path>` (or move the old file away first) to make a new key.
2. Put the new public key in `MOD_SIGNING_KEYS`. After a leak, remove the old one. Release a new ModDeck version.
3. After a leak, revoke any release you didn't make.

## Publishing a mod update
One-time setup:
1. Create the **public** GitHub repository `DoctorL1n/ModDeck-mods`. It can be empty; only its releases are used.
2. Make the signing key: `node scripts/mod-keygen.cjs` (done; it refuses to overwrite an existing key).

Each update:
1. In `mods/<id>/mod.json`, raise `version` and add a `changelog` entry for it. If the update needs a newer ModDeck, set `minAppVersion` (default `0.3.0`); older apps then keep the version they have.
2. Build the DLL, for example `npm run build:spdh`. It's written to `mods/<id>/bin/`.
3. Sign it:
   ```powershell
   npm run publish-mod -- spdh
   ```
   This writes `release/mods/<id>-v<version>/` (the DLL and `release.json`) and prints the next steps. It refuses a DLL older than the mod's source files.
4. On GitHub, create a release in `DoctorL1n/ModDeck-mods` with the tag `<id>-v<version>` (the script prints the link) and attach the DLL. Attaching `release.json` too is fine.
5. In ModDeck (signed in as the owner): **Owner Panel → Releases → Import release.json**. ModDeck checks the signature and downloads the DLL from GitHub to check it. Then:
   - **Add and publish**: players get it at their next check;
   - **Add as draft**: only you see it, until you click **Publish**.
   A mod that has no database row yet gets one with the status **Testing**; set it to Working in the Mods tab when it's ready.
6. Optional: **Owner Panel → News → New entry**. Pick the mod and version, then "Use the mod's changelog" fills the lines from `mod.json`.

### Rolling back
- **Unpublish**: players go back to the previous published release, or to the installer's copy, at their next check. Use it for a release with a bug.
- **Revoke**: ModDeck refuses to load that version anywhere, including copies already downloaded and the installer's copy of that version. Use it for a harmful or badly broken release.

Both can be undone from the same list.

## Costs (free tiers)
| Service | Free limit | Use |
|---|---|---|
| GitHub Releases | No bandwidth limit, 2 GB per file | Every mod download |
| Supabase database | 500 MB | A few KB per release or news entry |
| Supabase egress | 5 GB a month | Per check, about 100 bytes when nothing changed; a few KB when something did |

A free Supabase project pauses after a week with no requests. Players' checks count as requests, so it stays awake while anyone uses ModDeck. A paused project only stops the online features; mods keep working from the installer and from downloads.

## Testing
```powershell
npm run test:remote
```
This builds the signing, download and mod-list code and runs 31 tests in Electron, with a local server in place of GitHub. It signs a test release with your key, so it needs `~/.moddeck/mod-signing-key.pem`.

Code: `src/main/remote/` (release checks, downloads, the saved list), `src/main/mods.ts` (which version to use), `scripts/publish-mod.cjs`, the `mod_releases`, `changelog_entries` and `catalog_state` sections of `supabase/schema.sql`, and `src/renderer/src/components/OwnerReleases.tsx`.
