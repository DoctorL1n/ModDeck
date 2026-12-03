// Builds the app icons from resources/brand/dragon.svg.
// Run with: npm run icons   (uses Electron's Chromium to rasterize, so no extra dependencies)
//
// Outputs:
//   build/icon.ico            Windows exe, installer, shortcut and taskbar icon (16-256 px)
//   build/icon.png            512 px icon (electron-builder, window icon in dev)
//   resources/brand/icon.svg  the composed tile, for reference
const { app, BrowserWindow } = require('electron')
const fs = require('node:fs')
const path = require('node:path')

const root = path.join(__dirname, '..')
const markSvg = fs.readFileSync(path.join(root, 'resources', 'brand', 'dragon.svg'), 'utf8')

// Everything between <svg ...> and </svg>, so the mark can be nested inside the tile.
const markInner = markSvg.slice(markSvg.indexOf('>', markSvg.indexOf('<svg')) + 1, markSvg.lastIndexOf('</svg>'))

/** The rounded tile with the dragon on it. `small` hides fine detail that turns to mush below 40 px. */
function tileSvg(small) {
  const hide = small
    ? '<style>.detail{display:none}.dragon-eye{transform-box:fill-box;transform-origin:center;transform:scale(1.6)}</style>'
    : ''
  // Crop the mark's empty margin so the head fills the tile; tighter still at tiny sizes.
  const view = small ? '78 52 356 430' : '44 40 424 440'
  return `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 512 512">
  <defs>
    <radialGradient id="tileBg" cx=".5" cy=".4" r=".72">
      <stop offset="0" stop-color="#5b21b6" />
      <stop offset=".55" stop-color="#2a1056" />
      <stop offset="1" stop-color="#120822" />
    </radialGradient>
  </defs>
  <rect width="512" height="512" rx="112" fill="url(#tileBg)" />
  <rect x="2" y="2" width="508" height="508" rx="110" fill="none" stroke="#fff" stroke-opacity=".1" stroke-width="4" />
  <svg x="${small ? 18 : 30}" y="${small ? 14 : 26}" width="${small ? 476 : 452}" height="${small ? 484 : 464}" viewBox="${view}" preserveAspectRatio="xMidYMid meet">${hide}${markInner}</svg>
</svg>`
}

const ICO_SIZES = [16, 20, 24, 32, 40, 48, 64, 96, 128, 256]

function buildIco(pngs) {
  const header = Buffer.alloc(6)
  header.writeUInt16LE(0, 0)
  header.writeUInt16LE(1, 2)
  header.writeUInt16LE(pngs.length, 4)
  const entries = []
  let offset = 6 + 16 * pngs.length
  for (const { size, data } of pngs) {
    const e = Buffer.alloc(16)
    e.writeUInt8(size >= 256 ? 0 : size, 0)
    e.writeUInt8(size >= 256 ? 0 : size, 1)
    e.writeUInt8(0, 2)
    e.writeUInt8(0, 3)
    e.writeUInt16LE(1, 4)
    e.writeUInt16LE(32, 6)
    e.writeUInt32LE(data.length, 8)
    e.writeUInt32LE(offset, 12)
    offset += data.length
    entries.push(e)
  }
  return Buffer.concat([header, ...entries, ...pngs.map((p) => p.data)])
}

app.disableHardwareAcceleration()
app.whenReady().then(async () => {
  const win = new BrowserWindow({ show: false, webPreferences: { offscreen: true } })
  await win.loadURL('data:text/html,<html><body></body></html>')

  const jobs = [...ICO_SIZES.map((size) => ({ size, small: size < 40 })), { size: 512, small: false }]
  const rendered = await win.webContents.executeJavaScript(`(async () => {
    const jobs = ${JSON.stringify(jobs.map((j) => ({ size: j.size, svg: tileSvg(j.small) })))};
    const out = [];
    for (const { size, svg } of jobs) {
      const img = new Image();
      img.src = 'data:image/svg+xml;base64,' + btoa(unescape(encodeURIComponent(svg)));
      await img.decode();
      const c = document.createElement('canvas');
      c.width = c.height = size;
      const g = c.getContext('2d');
      g.imageSmoothingQuality = 'high';
      g.drawImage(img, 0, 0, size, size);
      out.push({ size, b64: c.toDataURL('image/png').split(',')[1] });
    }
    return out;
  })()`)

  const pngs = rendered.map((r) => ({ size: r.size, data: Buffer.from(r.b64, 'base64') }))
  const outDir = path.join(root, 'build')
  fs.mkdirSync(outDir, { recursive: true })
  fs.writeFileSync(path.join(outDir, 'icon.ico'), buildIco(pngs.filter((p) => ICO_SIZES.includes(p.size))))
  fs.writeFileSync(path.join(outDir, 'icon.png'), pngs.find((p) => p.size === 512).data)
  fs.writeFileSync(path.join(root, 'resources', 'brand', 'icon.svg'), tileSvg(false))

  // Optional preview sheet: npm run icons -- --preview <dir>
  const i = process.argv.indexOf('--preview')
  if (i > 0 && process.argv[i + 1]) {
    const dir = process.argv[i + 1]
    fs.mkdirSync(dir, { recursive: true })
    for (const p of pngs) fs.writeFileSync(path.join(dir, `icon-${p.size}.png`), p.data)
  }

  console.log(`icons written: build/icon.ico (${ICO_SIZES.join(', ')} px), build/icon.png (512 px)`)
  app.quit()
})
