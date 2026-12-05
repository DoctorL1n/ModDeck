// Shared by mod-keygen.cjs and publish-mod.cjs: where the signing key lives and how keys are shown.
// The private key signs remote mod releases. It stays on the owner's PC: never commit or upload it.
const crypto = require('node:crypto')
const fs = require('node:fs')
const os = require('node:os')
const path = require('node:path')

const root = path.join(__dirname, '..', '..')
const defaultKeyPath = path.join(os.homedir(), '.moddeck', 'mod-signing-key.pem')

/** Public key as ModDeck stores it: SPKI DER, base64. */
const publicKeyText = (key) =>
  (key instanceof crypto.KeyObject && key.type === 'public' ? key : crypto.createPublicKey(key))
    .export({ type: 'spki', format: 'der' })
    .toString('base64')

/** Short fingerprint for people to compare: the first 16 hex digits of SHA-256 over the SPKI DER. */
const fingerprint = (publicB64) =>
  crypto
    .createHash('sha256')
    .update(Buffer.from(publicB64, 'base64'))
    .digest('hex')
    .slice(0, 16)
    .replace(/(.{4})(?!$)/g, '$1 ')

/** The keys the app accepts, read from MOD_SIGNING_KEYS in src/shared/constants.ts. */
function trustedKeys() {
  const text = fs.readFileSync(path.join(root, 'src', 'shared', 'constants.ts'), 'utf8')
  const block = /MOD_SIGNING_KEYS[^=]*=\s*\[([\s\S]*?)\]/.exec(text)
  return block ? [...block[1].matchAll(/'([A-Za-z0-9+/=]+)'/g)].map((m) => m[1]) : []
}

function loadPrivateKey(file = defaultKeyPath) {
  if (!fs.existsSync(file)) {
    throw new Error(`No signing key at ${file}. Create one with: node scripts/mod-keygen.cjs`)
  }
  const key = crypto.createPrivateKey(fs.readFileSync(file))
  if (key.asymmetricKeyType !== 'ed25519') throw new Error(`${file} is not an Ed25519 key.`)
  return key
}

module.exports = { root, defaultKeyPath, publicKeyText, fingerprint, trustedKeys, loadPrivateKey }
