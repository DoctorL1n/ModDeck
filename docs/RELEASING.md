# Releasing a ModDeck update

Installed copies of ModDeck check for updates each time they start (`src/main/updater.ts`):

1. They read `latest.yml` from `UPDATE_FEED_URL` in `src/shared/constants.ts`.
2. If it names a newer version, they download that installer and check its SHA-512.
3. They run the installer silently, and it reopens ModDeck when it's done.

Development builds never install updates. While `UPDATE_FEED_URL` is empty, no checks happen.

## One-time setup
1. Choose where releases live. GitHub Releases is the simplest option, because the installer is too big for Supabase's 50 MB free-tier file limit.
2. Set `UPDATE_FEED_URL` to `https://github.com/<owner>/<repo>/releases/latest/download` (done: `DoctorL1n/ModDeck`).
3. Add a publish target to `package.json` → `build`, so electron-builder writes `latest.yml` (done):
   ```json
   "publish": [{ "provider": "github", "owner": "<owner>", "repo": "<repo>", "releaseType": "release" }]
   ```

## Every release
1. Bump `version` in `package.json`, for example `0.2.0` → `0.3.0`.
2. Add an entry with the same version at the top of `APP_CHANGELOG` in `src/shared/changelog.ts`. The "What's new" popup shows it once after the update. Players can hide it with "Never show again", which only hides that version.
3. Run `npm run dist`, then `node scripts/release-assets.cjs`. The script copies these files to `release/v<version>/` and writes their hashes to `SHA256SUMS.txt`:
   - the installer;
   - `latest.yml`;
   - `injector.exe`;
   - `InHeatMod.dll`;
   - `SpdhMod.dll`.
4. Put the hash rows the script prints into the table in `VERIFY.md`, and change the version there. Commit, then tag the commit `v<version>` and push the tag.
5. Create a GitHub release from that tag. Upload every file in `release/v<version>/`.
6. Upload the installer, `injector.exe`, `InHeatMod.dll` and `SpdhMod.dll` to <https://www.virustotal.com>, so the report links in `VERIFY.md` work.

Every installed copy picks up the release the next time it starts.

## Updating only a mod
A new mod version doesn't need a ModDeck release. Sign it with `npm run publish-mod -- <mod id>`, attach the DLL to a release in `DoctorL1n/ModDeck-mods`, then import `release.json` in Owner Panel → Releases. The steps are in [REMOTE-MODS.md](REMOTE-MODS.md#publishing-a-mod-update).

A ModDeck release still includes the latest mods in the installer, so new players don't have to download them.

## Testing the updater
Point a development build at any folder that serves a `latest.yml` and an installer:

```powershell
$env:MODDECK_UPDATE_URL = 'http://127.0.0.1:47400/ok'; npm run dev
```

The dev build downloads and verifies the installer but never runs it.
