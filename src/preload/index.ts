import { contextBridge, ipcRenderer, type IpcRendererEvent } from 'electron'
import { IPC } from '@shared/constants'
import type { AuthCallback, LoadProgress, ModDeckApi, RemoteState, ScanProgress, UpdateState } from '@shared/types'

function listen<T>(channel: string, cb: (payload: T) => void): () => void {
  const handler = (_e: IpcRendererEvent, payload: T): void => cb(payload)
  ipcRenderer.on(channel, handler)
  return () => ipcRenderer.removeListener(channel, handler)
}

const api: ModDeckApi = {
  appInfo: () => ipcRenderer.invoke(IPC.appInfo),
  scan: () => ipcRenderer.invoke(IPC.scan),
  onScanProgress: (cb) => listen<ScanProgress>(IPC.scanProgress, cb),
  getDetails: (appIds) => ipcRenderer.invoke(IPC.details, appIds),
  listMods: () => ipcRenderer.invoke(IPC.modsList),
  loadMod: (modId) => ipcRenderer.invoke(IPC.modLoad, modId),
  onLoadProgress: (cb) => listen<LoadProgress>(IPC.modLoadProgress, cb),
  cancelLoad: (modId) => ipcRenderer.invoke(IPC.modLoadCancel, modId),
  modStatus: (modId) => ipcRenderer.invoke(IPC.modStatus, modId),
  openExternal: (url) => ipcRenderer.invoke(IPC.openExternal, url),
  openGameFolder: (gameId) => ipcRenderer.invoke(IPC.openGameFolder, gameId),
  searchSteam: (query) => ipcRenderer.invoke(IPC.steamSearch, query),
  update: {
    state: () => ipcRenderer.invoke(IPC.updateState),
    onState: (cb) => listen<UpdateState>(IPC.updateEvent, cb),
    skip: () => ipcRenderer.invoke(IPC.updateSkip),
    download: () => ipcRenderer.invoke(IPC.updateDownload),
    install: () => ipcRenderer.invoke(IPC.updateInstall)
  },
  auth: {
    begin: () => ipcRenderer.invoke(IPC.authBegin),
    onCallback: (cb) => listen<AuthCallback>(IPC.authCallback, cb)
  },
  remote: {
    state: () => ipcRenderer.invoke(IPC.remoteState),
    onState: (cb) => listen<RemoteState>(IPC.remoteEvent, cb),
    refresh: () => ipcRenderer.invoke(IPC.remoteRefresh),
    checkRelease: (json) => ipcRenderer.invoke(IPC.remoteCheckRelease, json)
  }
}

contextBridge.exposeInMainWorld('moddeck', api)
