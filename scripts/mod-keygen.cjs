// Creates the Ed25519 key that signs remote mod releases. Run it once:
//   node scripts/mod-keygen.cjs
// The private key is written to %USERPROFILE%\.moddeck\mod-signing-key.pem (never inside the repo).
// Back that file up (a password manager or a USB stick): without it you can't publish remote mods
// until an app release trusts a new key. Then put the printed public key in MOD_SIGNING_KEYS
// (src/shared/constants.ts) and release the app.
// If the key already exists, this only prints its public key.
const crypto = require('node:crypto')
const fs = require('node:fs')
const path = require('node:path')
const { defaultKeyPath, publicKeyText, fingerprint, trustedKeys } = require('./lib/mod-signing.cjs')

const file = process.argv[2] ? path.resolve(process.argv[2]) : defaultKeyPath
let publicB64

if (fs.existsSync(file)) {
  publicB64 = publicKeyText(fs.readFileSync(file))
  console.log(`A signing key already exists: ${file}`)
} else {
  const { privateKey, publicKey } = crypto.generateKeyPairSync('ed25519')
  fs.mkdirSync(path.dirname(file), { recursive: true })
  // 'wx' refuses to overwrite a key that appeared in the meantime.
  fs.writeFileSync(file, privateKey.export({ type: 'pkcs8', format: 'pem' }), { flag: 'wx', mode: 0o600 })
  publicB64 = publicKeyText(publicKey)
  console.log(`New signing key written to ${file}`)
  console.log('Back this file up now. Never commit, upload or share it.')
}

console.log('')
console.log(`Public key:  ${publicB64}`)
console.log(`Fingerprint: ${fingerprint(publicB64)}`)
console.log(
  trustedKeys().includes(publicB64)
    ? 'ModDeck already trusts this key (MOD_SIGNING_KEYS in src/shared/constants.ts).'
    : 'Add the public key to MOD_SIGNING_KEYS in src/shared/constants.ts and release the app.'
)
