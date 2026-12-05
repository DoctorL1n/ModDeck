// Signs a mod release for remote delivery. Build the mod first (e.g. npm run build:spdh), then:
//   node scripts/publish-mod.cjs <mod-id>
// It reads mods/<id>/mod.json and mods/<id>/bin/<dll>, signs them with your private key
// (%USERPROFILE%\.moddeck\mod-signing-key.pem) and writes release/mods/<id>-v<version>/:
//   <dll>         attach it to a GitHub release tagged <id>-v<version> in DoctorL1n/ModDeck-mods
//   release.json  import it in ModDeck: Owner Panel -> Releases
// Options: --key <file>  another private key file
//          --out <dir>   another output folder
//          --url-prefix <url>  another download location (tests only; ModDeck and the database refuse it)
const crypto = require('node:crypto')
const fs = require('node:fs')
const path = require('node:path')
const { root, defaultKeyPath, publicKeyText, fingerprint, trustedKeys, loadPrivateKey } = require('./lib/mod-signing.cjs')

const MODS_REPO = 'DoctorL1n/ModDeck-mods'
const DOWNLOAD_PREFIX = `https://github.com/${MODS_REPO}/releases/download/`
// First ModDeck version that downloads mods. A mod.json can ask for a newer one with "minAppVersion".
const DEFAULT_MIN_APP = '0.3.0'
const SEMVER = /^\d{1,4}\.\d{1,4}\.\d{1,4}$/

function fail(message) {
  console.error(`publish-mod: ${message}`)
  process.exit(1)
}

function args() {
  const out = { id: null, key: defaultKeyPath, out: path.join(root, 'release', 'mods'), prefix: DOWNLOAD_PREFIX }
  const a = process.argv.slice(2)
  for (let i = 0; i < a.length; i++) {
    if (a[i] === '--key') out.key = path.resolve(a[++i] ?? '')
    else if (a[i] === '--out') out.out = path.resolve(a[++i] ?? '')
    else if (a[i] === '--url-prefix') out.prefix = a[++i] ?? ''
    else if (!a[i].startsWith('--') && !out.id) out.id = a[i]
    else fail(`unknown option ${a[i]}`)
  }
  if (!out.id) fail('usage: node scripts/publish-mod.cjs <mod-id> [--key <file>] [--out <dir>]')
  return out
}

/** Newest modification time of the files under `dir`, or 0. */
function newestMtime(dir) {
  let newest = 0
  if (!fs.existsSync(dir)) return 0
  for (const e of fs.readdirSync(dir, { withFileTypes: true })) {
    const p = path.join(dir, e.name)
    newest = Math.max(newest, e.isDirectory() ? newestMtime(p) : fs.statSync(p).mtimeMs)
  }
  return newest
}

const opt = args()
if (!/^[a-z0-9][a-z0-9-]{0,39}$/.test(opt.id)) fail(`"${opt.id}" isn't a mod id (lowercase letters, digits and dashes).`)

const modDir = path.join(root, 'mods', opt.id)
const manifestFile = path.join(modDir, 'mod.json')
if (!fs.existsSync(manifestFile)) fail(`no ${path.relative(root, manifestFile)}`)
const manifest = JSON.parse(fs.readFileSync(manifestFile, 'utf8'))

if (manifest.id !== opt.id) fail(`mod.json says id "${manifest.id}", expected "${opt.id}".`)
if (!SEMVER.test(manifest.version ?? '')) fail(`mod.json version "${manifest.version}" must look like 1.2.3.`)
if (!/^[\w.-]+\.dll$/i.test(manifest.dll ?? '')) fail(`mod.json dll "${manifest.dll}" must be a plain .dll file name.`)
const minAppVersion = manifest.minAppVersion ?? DEFAULT_MIN_APP
if (!SEMVER.test(minAppVersion)) fail(`mod.json minAppVersion "${minAppVersion}" must look like 1.2.3.`)

const dllFile = path.join(modDir, 'bin', manifest.dll)
if (!fs.existsSync(dllFile)) fail(`${path.relative(root, dllFile)} doesn't exist. Build the mod first.`)
const dllTime = fs.statSync(dllFile).mtimeMs
const srcTime = newestMtime(path.join(root, 'native', opt.id, 'src'))
if (srcTime > dllTime) fail(`${manifest.dll} is older than the code in native/${opt.id}/src. Build the mod again first.`)

const bytes = fs.readFileSync(dllFile)
const tag = `${manifest.id}-v${manifest.version}`
const record = {
  format: 1,
  modId: manifest.id,
  version: manifest.version,
  minAppVersion,
  file: {
    name: manifest.dll,
    url: `${opt.prefix}${tag}/${manifest.dll}`,
    size: bytes.length,
    sha256: crypto.createHash('sha256').update(bytes).digest('hex')
  },
  manifest,
  signedAt: new Date().toISOString()
}

let key
try {
  key = loadPrivateKey(opt.key)
} catch (err) {
  fail(err.message)
}
// The signature covers these exact bytes; ModDeck checks them before it reads anything in them.
const recordText = JSON.stringify(record, null, 2)
const signature = crypto.sign(null, Buffer.from(recordText, 'utf8'), key).toString('base64')
const publicB64 = publicKeyText(key)
if (!crypto.verify(null, Buffer.from(recordText, 'utf8'), crypto.createPublicKey(key), Buffer.from(signature, 'base64'))) {
  fail('the new signature does not verify (this should not happen).')
}

const outDir = path.join(opt.out, tag)
fs.mkdirSync(outDir, { recursive: true })
fs.copyFileSync(dllFile, path.join(outDir, manifest.dll))
fs.writeFileSync(path.join(outDir, 'release.json'), JSON.stringify({ record: recordText, signature }, null, 2) + '\n')

console.log(`Signed ${manifest.name} ${manifest.version} (${(bytes.length / 1048576).toFixed(2)} MB, SHA-256 ${record.file.sha256})`)
console.log(`Key fingerprint: ${fingerprint(publicB64)}`)
if (!trustedKeys().includes(publicB64)) {
  console.log('WARNING: this key is not in MOD_SIGNING_KEYS (src/shared/constants.ts), so ModDeck will refuse this release.')
}
if (opt.prefix !== DOWNLOAD_PREFIX) console.log(`WARNING: test download location ${opt.prefix}; ModDeck and the database refuse it.`)
console.log('')
console.log(`Files: ${outDir}`)
console.log(`1. Create a release tagged ${tag} and attach ${manifest.dll}:`)
console.log(`   https://github.com/${MODS_REPO}/releases/new?tag=${tag}`)
console.log('2. In ModDeck: Owner Panel -> Releases -> Import release.json, then Publish.')
