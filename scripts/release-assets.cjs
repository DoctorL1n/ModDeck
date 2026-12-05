// Collects the files for a GitHub release into release/v<version>/ and writes SHA256SUMS.txt.
// Run it after `npm run dist`:  node scripts/release-assets.cjs
// It also prints the hash rows for the table in VERIFY.md.
const { createHash } = require('node:crypto')
const fs = require('node:fs')
const path = require('node:path')

const root = path.join(__dirname, '..')
const { version } = require('../package.json')
const unpacked = path.join(root, 'dist', 'win-unpacked')

// Uploaded to the release. injector.exe and the mod DLL are attached on their own so virus
// scanners (and Nexus Mods moderators) can check them without unpacking the installer.
const assets = [
  path.join(root, 'dist', `ModDeck-Setup-${version}.exe`),
  path.join(root, 'dist', 'latest.yml'),
  path.join(unpacked, 'resources', 'bin', 'injector.exe'),
  path.join(unpacked, 'resources', 'mods', 'in-heat', 'bin', 'InHeatMod.dll'),
  path.join(unpacked, 'resources', 'mods', 'spdh', 'bin', 'SpdhMod.dll'),
  path.join(unpacked, 'resources', 'mods', 'squirt-game', 'bin', 'SquirtGameMod.dll'),
]
// Only listed in VERIFY.md (it's inside the installer).
const installedOnly = [path.join(unpacked, 'ModDeck.exe')]

function sha256(file) {
  return new Promise((resolve, reject) => {
    const hash = createHash('sha256')
    fs.createReadStream(file)
      .on('data', (c) => hash.update(c))
      .on('end', () => resolve(hash.digest('hex')))
      .on('error', reject)
  })
}

async function main() {
  for (const f of [...assets, ...installedOnly]) {
    if (!fs.existsSync(f)) {
      console.error(`Missing ${path.relative(root, f)}. Run npm run dist first.`)
      process.exit(1)
    }
  }
  const out = path.join(root, 'release', `v${version}`)
  fs.rmSync(out, { recursive: true, force: true })
  fs.mkdirSync(out, { recursive: true })

  const sums = []
  console.log('Rows for VERIFY.md:')
  for (const f of [...assets, ...installedOnly]) {
    const name = path.basename(f)
    if (assets.includes(f)) fs.copyFileSync(f, path.join(out, name))
    if (name.endsWith('.yml')) continue
    const hash = await sha256(f)
    if (assets.includes(f)) sums.push(`${hash}  ${name}`)
    console.log(`| \`${name}\` | \`${hash}\` | [report](https://www.virustotal.com/gui/file/${hash}) |`)
  }
  fs.writeFileSync(path.join(out, 'SHA256SUMS.txt'), sums.join('\n') + '\n')
  console.log(`\nUpload every file in ${path.relative(root, out)} to the v${version} release.`)
}

main().catch((e) => {
  console.error(e)
  process.exit(1)
})
