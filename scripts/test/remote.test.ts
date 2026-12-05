// Remote mod tests. Run with: node scripts/test/run-remote-tests.cjs (bundled, then run inside Electron).
import { app } from 'electron'
import { createHash, generateKeyPairSync, sign, type KeyObject } from 'node:crypto'
import { existsSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs'
import { createServer, type ServerResponse } from 'node:http'
import type { AddressInfo } from 'node:net'
import { join } from 'node:path'
import { parseRelease, type ReleaseRules } from '../../src/main/remote/release'
import { downloadedVersions, ensureDownloaded, prune, verifyDownloaded, type StoreOptions } from '../../src/main/remote/store'
import { applyCatalog, parseNews, type CatalogCache, type ReleaseRow } from '../../src/main/remote/catalog'
import { loadMods, prepareRemoteMod } from '../../src/main/mods'
import { compareVersions } from '../../src/shared/version'

const work = process.env.MODDECK_TEST_WORK!
app.setPath('userData', join(work, 'userData'))
process.env.LOCALAPPDATA = join(work, 'local')

const results: { name: string; ok: boolean; error?: string }[] = []
async function test(name: string, fn: () => Promise<void> | void): Promise<void> {
  try {
    await fn()
    results.push({ name, ok: true })
  } catch (err) {
    results.push({ name, ok: false, error: err instanceof Error ? err.message : String(err) })
  }
}
function ok(cond: unknown, what: string): void {
  if (!cond) throw new Error(what)
}
function eq(actual: unknown, expected: unknown, what: string): void {
  if (JSON.stringify(actual) !== JSON.stringify(expected)) throw new Error(`${what}: expected ${JSON.stringify(expected)}, got ${JSON.stringify(actual)}`)
}
async function rejects(p: Promise<unknown>, pattern: RegExp, what: string): Promise<void> {
  try {
    await p
  } catch (err) {
    const m = err instanceof Error ? err.message : String(err)
    if (!pattern.test(m)) throw new Error(`${what}: unexpected error "${m}"`)
    return
  }
  throw new Error(`${what}: no error`)
}

const keyPair = (): { priv: KeyObject; pub: string } => {
  const { privateKey, publicKey } = generateKeyPairSync('ed25519')
  return { priv: privateKey, pub: publicKey.export({ type: 'spki', format: 'der' }).toString('base64') }
}
const trusted = keyPair()
const stranger = keyPair()
const realManifest = JSON.parse(readFileSync(join(process.env.MODDECK_TEST_ROOT!, 'mods', 'spdh', 'mod.json'), 'utf8'))

// ---- local file server -------------------------------------------------------
type Route = (res: ServerResponse, hit: number) => void
const routes = new Map<string, Route>()
const hits = new Map<string, number>()
const server = createServer((req, res) => {
  const n = (hits.get(req.url!) ?? 0) + 1
  hits.set(req.url!, n)
  const route = routes.get(req.url!)
  if (route) route(res, n)
  else res.writeHead(404).end()
})

function makeRelease(o: {
  base: string
  modId?: string
  version: string
  bytes: Buffer
  key?: KeyObject
  minAppVersion?: string
  manifest?: Record<string, unknown>
  url?: string
}): { row: { record: string; signature: string }; sha256: string; path: string } {
  const modId = o.modId ?? 'spdh'
  const manifest = { ...realManifest, id: modId, version: o.version, ...(o.manifest ?? {}) }
  const path = `/${modId}-v${o.version}/${manifest.dll}`
  const sha256 = createHash('sha256').update(o.bytes).digest('hex')
  const record = JSON.stringify(
    {
      format: 1,
      modId,
      version: o.version,
      minAppVersion: o.minAppVersion ?? '0.3.0',
      file: { name: manifest.dll, url: o.url ?? `${o.base}${modId}-v${o.version}/${manifest.dll}`, size: o.bytes.length, sha256 },
      manifest,
      signedAt: new Date().toISOString()
    },
    null,
    2
  )
  const signature = sign(null, Buffer.from(record, 'utf8'), o.key ?? trusted.priv).toString('base64')
  return { row: { record, signature }, sha256, path }
}

function catalog(rows: Partial<ReleaseRow>[]): CatalogCache {
  return {
    v: 1,
    revision: 1,
    syncedAt: Date.now(),
    releases: rows.map((r, i) => ({ id: i + 1, mod_id: 'spdh', version: '0.0.0', record: '', signature: '', is_published: true, revoked: false, ...r })),
    news: []
  }
}

async function run(): Promise<void> {
  await new Promise<void>((res) => server.listen(0, '127.0.0.1', res))
  const base = `http://127.0.0.1:${(server.address() as AddressInfo).port}/`
  const rules: ReleaseRules = { keys: [trusted.pub], downloadPrefix: base }
  const store: StoreOptions = { dir: join(work, 'dl'), hosts: ['127.0.0.1'], allowHttp: true }
  const dll = Buffer.from('MZ fake mod dll '.repeat(5000))

  // ---- signatures and records ----------------------------------------------------
  const good = makeRelease({ base, version: '0.1.1', bytes: dll })
  await test('a correctly signed release is accepted', () => {
    const r = parseRelease(good.row, rules)
    ok(!('error' in r), 'error' in r ? r.error : '')
    if ('error' in r) return
    eq([r.modId, r.version, r.file.sha256], ['spdh', '0.1.1', good.sha256], 'fields')
    ok(r.manifest.tabs.length > 0 && r.manifest.game.processName === 'SPDH.exe', 'manifest')
  })
  await test('one changed byte in the record is refused', () => {
    const r = parseRelease({ ...good.row, record: good.row.record.replace('"0.1.1"', '"0.1.2"') }, rules)
    ok('error' in r && /signature/.test(r.error), 'expected a signature error')
  })
  await test('a release signed by another key is refused', () => {
    const r = parseRelease(makeRelease({ base, version: '0.1.1', bytes: dll, key: stranger.priv }).row, rules)
    ok('error' in r && /signature/.test(r.error), 'expected a signature error')
  })
  await test('a signed release pointing outside the download location is refused', () => {
    const r = parseRelease(makeRelease({ base, version: '0.1.1', bytes: dll, url: 'https://evil.example/SpdhMod.dll' }).row, rules)
    ok('error' in r && /file\.url/.test(r.error), 'expected a file.url error')
  })
  await test("a manifest that doesn't match the record is refused", () => {
    const r = parseRelease(makeRelease({ base, version: '0.1.1', bytes: dll, manifest: { version: '9.9.9' } }).row, rules)
    ok('error' in r, 'expected an error')
  })
  await test('a process name with a path is refused', () => {
    const r = parseRelease(makeRelease({ base, version: '0.1.1', bytes: dll, manifest: { game: { ...realManifest.game, processName: '..\\evil.exe' } } }).row, rules)
    ok('error' in r && /game/.test(r.error), 'expected a game error')
  })
  await test('unknown manifest fields are dropped', () => {
    const r = parseRelease(makeRelease({ base, version: '0.1.1', bytes: dll, manifest: { evil: 'x', game: { ...realManifest.game, extra: 1 } } }).row, rules)
    ok(!('error' in r), 'should be accepted')
    if ('error' in r) return
    ok(!('evil' in r.manifest) && !('extra' in r.manifest.game), 'unknown fields kept')
  })
  const published = process.env.MODDECK_TEST_PUBLISHED
  await test('release.json from publish-mod.cjs verifies with the key built into ModDeck', () => {
    if (!published || !existsSync(published)) throw new Error('skipped: no release.json (no signing key on this PC?)')
    const r = parseRelease(JSON.parse(readFileSync(published, 'utf8')))
    ok(!('error' in r), 'error' in r ? r.error : '')
  })

  // ---- downloads ---------------------------------------------------------------
  routes.set(good.path, (res) => res.writeHead(200, { 'Content-Length': dll.length }).end(dll))
  const goodRelease = parseRelease(good.row, rules)
  if ('error' in goodRelease) throw new Error(goodRelease.error)
  await test('a download is verified and stored', async () => {
    const file = await ensureDownloaded(goodRelease, undefined, store)
    ok(existsSync(file) && (await verifyDownloaded(goodRelease, store)), 'file missing or not verified')
    eq(hits.get(good.path), 1, 'requests')
  })
  await test('a verified file is not downloaded again', async () => {
    await ensureDownloaded(goodRelease, undefined, store)
    eq(hits.get(good.path), 1, 'requests')
  })
  await test('a file changed on disk fails the check and is downloaded again', async () => {
    const file = await ensureDownloaded(goodRelease, undefined, store)
    const bad = Buffer.from(dll)
    bad[100] ^= 0xff
    writeFileSync(file, bad)
    ok(!(await verifyDownloaded(goodRelease, store)), 'tampered file passed')
    await ensureDownloaded(goodRelease, undefined, store)
    ok(await verifyDownloaded(goodRelease, store), 'not repaired')
    eq(hits.get(good.path), 2, 'requests')
  })

  const wrong = makeRelease({ base, version: '0.2.0', bytes: dll })
  routes.set(wrong.path, (res) => {
    const other = Buffer.from(dll)
    other[0] ^= 0xff
    res.writeHead(200, { 'Content-Length': other.length }).end(other)
  })
  await test('a file that differs from the signed checksum is refused and not kept', async () => {
    const r = parseRelease(wrong.row, rules) as Exclude<ReturnType<typeof parseRelease>, { error: string }>
    await rejects(ensureDownloaded(r, undefined, store), /checksum/, 'download')
    eq(await downloadedVersions('spdh', store).then((v) => v.includes('0.2.0') && existsSync(join(store.dir, 'spdh', '0.2.0', 'SpdhMod.dll'))), false, 'file kept')
    eq(existsSync(join(store.dir, 'spdh', '0.2.0', 'SpdhMod.dll.part')), false, '.part kept')
  })

  const big = makeRelease({ base, version: '0.2.1', bytes: dll })
  routes.set(big.path, (res) => {
    res.writeHead(200) // no Content-Length: chunked, so only the stream check can catch it
    res.write(dll)
    res.end(Buffer.from('extra bytes'))
  })
  await test('a file bigger than signed is stopped', async () => {
    const r = parseRelease(big.row, rules) as Exclude<ReturnType<typeof parseRelease>, { error: string }>
    await rejects(ensureDownloaded(r, undefined, store), /too big/, 'download')
  })

  const missing = makeRelease({ base, version: '0.2.2', bytes: dll })
  await test('a file missing on the server fails at once', async () => {
    const r = parseRelease(missing.row, rules) as Exclude<ReturnType<typeof parseRelease>, { error: string }>
    const t = Date.now()
    await rejects(ensureDownloaded(r, undefined, store), /404/, 'download')
    ok(Date.now() - t < 1000, 'retried a 404')
  })

  const flaky = makeRelease({ base, version: '0.2.3', bytes: dll })
  routes.set(flaky.path, (res, n) => (n === 1 ? res.writeHead(500).end() : res.writeHead(200, { 'Content-Length': dll.length }).end(dll)))
  await test('a server error is retried', async () => {
    const r = parseRelease(flaky.row, rules) as Exclude<ReturnType<typeof parseRelease>, { error: string }>
    await ensureDownloaded(r, undefined, store)
    eq(hits.get(flaky.path), 2, 'requests')
  })

  await test('a download from a host not on the list is refused', async () => {
    await rejects(ensureDownloaded(goodRelease, undefined, { ...store, dir: join(work, 'dl2'), hosts: ['github.com'] }), /doesn't download mods from/, 'download')
  })

  await test('prune keeps only the listed versions', async () => {
    for (const v of ['0.1.0', '0.1.1', '0.1.2']) mkdirSync(join(store.dir, 'pruned', v), { recursive: true })
    await prune('pruned', ['0.1.2', '0.1.1'], store)
    eq((await downloadedVersions('pruned', store)).sort(), ['0.1.1', '0.1.2'], 'versions')
  })

  // ---- the mod list --------------------------------------------------------------
  // Bundled copy: spdh 0.1.0 in <app>/mods, like the installer's resources\mods.
  const bundledDir = join(app.getAppPath(), 'mods', 'spdh')
  mkdirSync(join(bundledDir, 'bin'), { recursive: true })
  writeFileSync(join(bundledDir, 'mod.json'), JSON.stringify({ ...realManifest, version: '0.1.0' }))
  writeFileSync(join(bundledDir, 'bin', realManifest.dll), Buffer.from('bundled dll'))
  const spdh = async (): Promise<{ source?: string; version: string; download?: { size: number } } | undefined> => (await loadMods()).find((m) => m.id === 'spdh')

  await test('with no catalog, the bundled copy is used', async () => {
    applyCatalog(catalog([]), rules)
    eq(await spdh().then((m) => [m?.source, m?.version]), ['bundled', '0.1.0'], 'mod')
  })
  const row = (r: ReturnType<typeof makeRelease>, extra: Partial<ReleaseRow> = {}): Partial<ReleaseRow> => {
    const v = (JSON.parse(r.row.record) as { version: string; modId: string })
    return { ...r.row, mod_id: v.modId, version: v.version, ...extra }
  }
  await test('a newer published release replaces the bundled copy', async () => {
    applyCatalog(catalog([row(good)]), rules)
    const m = await spdh()
    eq([m?.source, m?.version, m?.download?.size], ['remote', '0.1.1', dll.length], 'mod')
  })
  await test('a revoked release is never used', async () => {
    applyCatalog(catalog([row(good, { revoked: true })]), rules)
    eq(await spdh().then((m) => m?.version), '0.1.0', 'version')
  })
  await test('an unpublished release is not used', async () => {
    applyCatalog(catalog([row(good, { is_published: false })]), rules)
    eq(await spdh().then((m) => m?.version), '0.1.0', 'version')
  })
  await test('a release that needs a newer ModDeck is not used', async () => {
    applyCatalog(catalog([row(makeRelease({ base, version: '0.1.5', bytes: dll, minAppVersion: '9.0.0' }))]), rules)
    eq(await spdh().then((m) => m?.version), '0.1.0', 'version')
  })
  await test('a cached release with a bad signature is not used', async () => {
    applyCatalog(catalog([row(makeRelease({ base, version: '0.1.6', bytes: dll, key: stranger.priv }))]), rules)
    eq(await spdh().then((m) => m?.version), '0.1.0', 'version')
  })
  await test('on the same version the bundled copy wins', async () => {
    applyCatalog(catalog([row(makeRelease({ base, version: '0.1.0', bytes: dll }))]), rules)
    eq(await spdh().then((m) => m?.source), 'bundled', 'source')
  })
  await test('a revoked bundled version is hidden', async () => {
    applyCatalog(catalog([{ mod_id: 'spdh', version: '0.1.0', revoked: true, is_published: false }]), rules)
    eq(await spdh(), undefined, 'mod')
  })
  await test('a mod that exists only on the server appears', async () => {
    const other = makeRelease({ base, modId: 'newgame', version: '1.0.0', bytes: dll, manifest: { name: 'New Game Mod', dll: 'NewGame.dll', game: { name: 'New Game', processName: 'NewGame.exe' } } })
    applyCatalog(catalog([row(other)]), rules)
    const m = (await loadMods()).find((x) => x.id === 'newgame')
    eq([m?.source, m?.game.processName, m?.download?.size], ['remote', 'NewGame.exe', dll.length], 'mod')
  })

  // The default store only downloads from GitHub, so a release on the local server can't be
  // downloaded there: that exercises the fallback.
  await test('if a download fails, the bundled copy loads instead', async () => {
    applyCatalog(catalog([row(good)]), rules)
    const mod = (await loadMods()).find((m) => m.id === 'spdh')!
    eq([mod.version, !!mod.download], ['0.1.1', true], 'listed')
    const said: string[] = []
    const ready = await prepareRemoteMod(mod, (m) => said.push(m))
    eq([ready.source, ready.version], ['bundled', '0.1.0'], 'loaded')
    ok(said.some((s) => /instead/.test(s)), `no fallback message in ${JSON.stringify(said)}`)
  })
  const defaultDir = join(process.env.LOCALAPPDATA!, 'ModDeck', 'mods')
  await test('a downloaded release loads without downloading again', async () => {
    await ensureDownloaded(goodRelease, undefined, { ...store, dir: defaultDir })
    applyCatalog(catalog([row(good)]), rules)
    const mod = (await loadMods()).find((m) => m.id === 'spdh')!
    eq(mod.download, undefined, 'still marked for download')
    const said: string[] = []
    const ready = await prepareRemoteMod(mod, (m) => said.push(m))
    eq([ready.source, ready.version, said.length], ['remote', '0.1.1', 0], 'loaded')
    ok(existsSync(ready.dllPath), 'dll missing')
  })
  await test('a downloaded file changed on disk is not loaded', async () => {
    const file = join(defaultDir, 'spdh', '0.1.1', realManifest.dll)
    writeFileSync(file, Buffer.alloc(dll.length, 1))
    const mod = (await loadMods()).find((m) => m.id === 'spdh')!
    const ready = await prepareRemoteMod(mod, () => undefined)
    eq([ready.source, ready.version], ['bundled', '0.1.0'], 'loaded')
  })

  // ---- news and versions -----------------------------------------------------------
  await test('news: malformed entries are dropped, newest first', () => {
    const news = parseNews([
      { id: 1, title: 'Old', published_at: '2026-12-01T00:00:00Z', changes: [{ type: 'new', text: 'a' }, { type: 'bogus', text: 'b' }] },
      { id: 2, title: 'New', published_at: '2026-12-05T00:00:00Z', mod_id: 'spdh', changes: 'nope' },
      { id: 'x', title: 'Bad id', published_at: '2026-12-05T00:00:00Z' },
      { id: 3, published_at: '2026-12-05T00:00:00Z' },
      null
    ])
    eq(news.map((n) => [n.id, n.changes.length]), [[2, 0], [1, 1]], 'news')
  })
  await test('version comparison', () => {
    eq([compareVersions('0.10.0', '0.9.9'), compareVersions('1.0.0', '1.0'), compareVersions('0.2.2', '0.3.0')], [1, 0, -1], 'compare')
  })
}

app.whenReady().then(async () => {
  try {
    await run()
  } catch (err) {
    results.push({ name: 'test setup', ok: false, error: err instanceof Error ? err.stack : String(err) })
  }
  server.close()
  for (const r of results) console.log(`${r.ok ? 'PASS' : 'FAIL'}  ${r.name}${r.error ? `\n      ${r.error}` : ''}`)
  const failed = results.filter((r) => !r.ok).length
  console.log(`\n${results.length - failed} passed, ${failed} failed`)
  app.exit(failed ? 1 : 0)
})
