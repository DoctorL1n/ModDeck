// Tests for remote mods (signatures, downloads, the mod list), run inside Electron with no window:
//   node scripts/test/run-remote-tests.cjs
// Uses a throwaway key and a local test server; nothing touches Supabase or GitHub.
const { execFileSync, spawnSync } = require('node:child_process')
const fs = require('node:fs')
const os = require('node:os')
const path = require('node:path')

const root = path.join(__dirname, '..', '..')
const work = fs.mkdtempSync(path.join(os.tmpdir(), 'moddeck-remote-test-'))
const app = path.join(work, 'app')
fs.mkdirSync(app)

execFileSync(process.execPath, [path.join(root, 'node_modules', 'rolldown', 'bin', 'cli.mjs'), '-c', path.join(__dirname, 'rolldown.config.mjs')], {
  cwd: root,
  stdio: 'inherit',
  env: { ...process.env, MODDECK_TEST_OUT: path.join(app, 'test.cjs') }
})
// Electron reads the name and version from here; the tests pretend to be ModDeck 0.3.0.
fs.writeFileSync(path.join(app, 'package.json'), JSON.stringify({ name: 'moddeck-remote-test', version: '0.3.0', main: 'test.cjs' }))

// A real release.json signed with your key (if this PC has it), to check the script and the app agree.
const env = { ...process.env, MODDECK_TEST_WORK: work, MODDECK_TEST_ROOT: root, ELECTRON_ENABLE_LOGGING: '0' }
const pub = spawnSync(process.execPath, [path.join(root, 'scripts', 'publish-mod.cjs'), 'spdh', '--out', path.join(work, 'pub')], { encoding: 'utf8' })
if (pub.status === 0) env.MODDECK_TEST_PUBLISHED = path.join(work, 'pub', `spdh-v${require(path.join(root, 'mods', 'spdh', 'mod.json')).version}`, 'release.json')

const electron = require(path.join(root, 'node_modules', 'electron'))
const res = spawnSync(electron, [app], { stdio: 'inherit', env })
fs.rmSync(work, { recursive: true, force: true })
process.exit(res.status ?? 1)
