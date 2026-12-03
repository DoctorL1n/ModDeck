/** Local port the Discord/Supabase login redirects back to. Must match the Supabase redirect allow-list. */
export const AUTH_PORT = 47321
export const AUTH_PATH = '/auth/callback'
export const AUTH_REDIRECT_URL = `http://127.0.0.1:${AUTH_PORT}${AUTH_PATH}`

/**
 * Where installed copies of ModDeck look for updates: a folder URL that holds electron-builder's
 * latest.yml and the installer it names. For GitHub Releases that is
 * `https://github.com/<owner>/<repo>/releases/latest/download`. Empty = no update checks.
 */
export const UPDATE_FEED_URL = 'https://github.com/DoctorL1n/ModDeck/releases/latest/download'

/** Custom protocol used to serve game artwork to the renderer. */
export const MEDIA_SCHEME = 'moddeck-media'

export const IPC = {
  appInfo: 'app:info',
  scan: 'scan:run',
  scanProgress: 'scan:progress',
  details: 'details:get',
  modsList: 'mods:list',
  modLoad: 'mod:load',
  modLoadProgress: 'mod:load-progress',
  modStatus: 'mod:status',
  openExternal: 'shell:open-external',
  openGameFolder: 'shell:open-game-folder',
  steamSearch: 'steam:search',
  authBegin: 'auth:begin',
  authCallback: 'auth:callback',
  updateState: 'update:state',
  updateEvent: 'update:event',
  updateSkip: 'update:skip',
  updateDownload: 'update:download',
  updateInstall: 'update:install'
} as const
