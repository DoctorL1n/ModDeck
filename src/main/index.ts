import { app, BrowserWindow, ipcMain, protocol, shell } from 'electron'
import { join } from 'node:path'
import { release } from 'node:os'
import { IPC, MEDIA_SCHEME } from '@shared/constants'
import { modMatchesGame } from '@shared/match'
import type { LoadResult, ProcessStatus } from '@shared/types'
import { findGame, getLastScan, scanAll } from './scanner'
import { registerMediaProtocol } from './media'
import { getSteamDetails } from './metadata'
import { getMod, loadMods, prepareRemoteMod, updateDownloadedMods } from './mods'
import { getRemoteState, notifyModsChanged, onRemoteState, startRemoteSync, syncCatalog } from './remote/catalog'
import { checkReleaseJson } from './remote/check'
import { cancelLoad, getProcessStatus, loadMod } from './injector'
import { beginAuth } from './auth'
import { searchSteam } from './steamSearch'
import { downloadUpdate, getUpdateState, installUpdate, onUpdateState, skipUpdate, startUpdateCheck } from './updater'

/** "Windows 11 (10.0.26300)". os.version() still says "Windows 10" on many Windows 11 PCs, so use the build number. */
function osLabel(): string {
  const rel = release()
  const build = Number(rel.split('.')[2] ?? 0)
  return process.platform === 'win32' ? `Windows ${build >= 22000 ? 11 : 10} (${rel})` : `${process.platform} ${rel}`
}

protocol.registerSchemesAsPrivileged([
  { scheme: MEDIA_SCHEME, privileges: { standard: true, secure: true, supportFetchAPI: true, stream: true } }
])

let win: BrowserWindow | null = null

const isSafeExternal = (url: string): boolean => {
  try {
    const u = new URL(url)
    return u.protocol === 'https:' || u.protocol === 'steam:'
  } catch {
    return false
  }
}

function createWindow(): void {
  win = new BrowserWindow({
    width: 1440,
    height: 900,
    minWidth: 1100,
    minHeight: 680,
    show: false,
    title: 'ModDeck',
    // Packaged builds take the icon from the exe (electron-builder embeds build/icon.ico).
    ...(app.isPackaged ? {} : { icon: join(app.getAppPath(), 'build', 'icon.ico') }),
    backgroundColor: '#0b0e14',
    titleBarStyle: 'hidden',
    titleBarOverlay: { color: '#0b0e14', symbolColor: '#aab4c3', height: 48 },
    webPreferences: {
      preload: join(__dirname, '../preload/index.js'),
      sandbox: true,
      contextIsolation: true,
      nodeIntegration: false,
      spellcheck: false
    }
  })

  win.once('ready-to-show', () => win?.show())
  win.webContents.setWindowOpenHandler(({ url }) => {
    if (isSafeExternal(url)) void shell.openExternal(url)
    return { action: 'deny' }
  })
  win.webContents.on('will-navigate', (event, url) => {
    if (url !== win?.webContents.getURL()) event.preventDefault()
  })
  win.on('closed', () => (win = null))

  if (!app.isPackaged && process.env.ELECTRON_RENDERER_URL) {
    void win.loadURL(process.env.ELECTRON_RENDERER_URL)
  } else {
    void win.loadFile(join(__dirname, '../renderer/index.html'))
  }
}

function registerIpc(): void {
  ipcMain.handle(IPC.appInfo, () => ({
    version: app.getVersion(),
    isPackaged: app.isPackaged,
    electron: process.versions.electron,
    os: osLabel()
  }))

  ipcMain.handle(IPC.steamSearch, (_event, query: unknown) => (typeof query === 'string' ? searchSteam(query.slice(0, 200)) : []))

  ipcMain.handle(IPC.scan, (event) => scanAll((p) => event.sender.send(IPC.scanProgress, p)))

  ipcMain.handle(IPC.details, (_event, ids: unknown) => {
    if (!Array.isArray(ids)) return {}
    const appIds = ids.filter((n): n is number => Number.isInteger(n) && n > 0).slice(0, 300)
    return getSteamDetails(appIds)
  })

  ipcMain.handle(IPC.modsList, () => loadMods())

  ipcMain.handle(IPC.modLoad, async (event, modId: unknown): Promise<LoadResult> => {
    const mod = getMod(String(modId))
    if (!mod) return { ok: false, code: 'UNKNOWN_MOD', message: 'Unknown mod.' }
    const game = getLastScan()?.games.find((g) => modMatchesGame(mod, g))
    if (!game) return { ok: false, code: 'GAME_NOT_FOUND', message: `${mod.game.name} wasn't found on this PC.` }
    const prepare =
      mod.source === 'remote'
        ? async (say: (message: string) => void) => {
            const ready = await prepareRemoteMod(mod, say)
            if (mod.download) notifyModsChanged()
            return ready
          }
        : undefined
    return loadMod(mod, game, (p) => event.sender.send(IPC.modLoadProgress, p), prepare)
  })

  ipcMain.handle(IPC.modLoadCancel, (_event, modId: unknown): boolean => cancelLoad(String(modId)))

  ipcMain.handle(IPC.modStatus, async (_event, modId: unknown): Promise<ProcessStatus> => {
    const mod = getMod(String(modId))
    return mod ? getProcessStatus(mod) : { running: false, modLoaded: false }
  })

  ipcMain.handle(IPC.openExternal, async (_event, url: unknown) => {
    if (typeof url === 'string' && isSafeExternal(url)) await shell.openExternal(url)
  })

  ipcMain.handle(IPC.openGameFolder, async (_event, gameId: unknown) => {
    const game = findGame(String(gameId))
    if (game) await shell.openPath(game.installDir)
  })

  ipcMain.handle(IPC.updateState, () => getUpdateState())
  ipcMain.handle(IPC.updateSkip, () => skipUpdate())
  ipcMain.handle(IPC.updateDownload, () => downloadUpdate())
  ipcMain.handle(IPC.updateInstall, () => installUpdate())
  onUpdateState((s) => win?.webContents.send(IPC.updateEvent, s))

  ipcMain.handle(IPC.remoteState, () => getRemoteState())
  ipcMain.handle(IPC.remoteRefresh, () => syncCatalog())
  ipcMain.handle(IPC.remoteCheckRelease, (_event, json: unknown) => checkReleaseJson(json))
  onRemoteState((s) => win?.webContents.send(IPC.remoteEvent, s))

  ipcMain.handle(IPC.authBegin, () => {
    if (!win) throw new Error('No window')
    return beginAuth(win)
  })
}

// Development only: MODDECK_PROFILE=<name> runs with its own settings folder, so a test copy can
// run next to the installed ModDeck (they would otherwise share one single-instance lock).
if (!app.isPackaged && process.env.MODDECK_PROFILE) {
  app.setPath('userData', `${app.getPath('userData')}-${process.env.MODDECK_PROFILE.replace(/[^\w-]/g, '')}`)
}

if (!app.requestSingleInstanceLock()) {
  app.quit()
} else {
  app.on('second-instance', () => {
    if (!win) return
    if (win.isMinimized()) win.restore()
    win.focus()
  })

  app.whenReady().then(() => {
    app.setAppUserModelId('app.moddeck')
    registerMediaProtocol()
    registerIpc()
    createWindow()
    void startUpdateCheck()
    startRemoteSync(async () => {
      if (await updateDownloadedMods()) notifyModsChanged()
    })
  })

  app.on('window-all-closed', () => app.quit())
}
