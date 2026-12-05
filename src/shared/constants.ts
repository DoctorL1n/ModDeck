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

/** Public repository whose GitHub releases hold remote mod files (one release per mod version). */
export const MODS_REPO = 'DoctorL1n/ModDeck-mods'
export const MODS_DOWNLOAD_PREFIX = `https://github.com/${MODS_REPO}/releases/download/`
/** Hosts a mod download may end up on after GitHub's redirects. */
export const MODS_DOWNLOAD_HOSTS = ['github.com', 'objects.githubusercontent.com', 'release-assets.githubusercontent.com']

/**
 * Ed25519 public keys (SPKI DER, base64) that may sign remote mod releases. ModDeck refuses any
 * release whose signature doesn't match one of them. The private key stays on the owner's PC
 * (scripts/mod-keygen.cjs). To replace a key: add the new one, release the app, then drop the old one.
 */
export const MOD_SIGNING_KEYS: readonly string[] = [
  'MCowBQYDK2VwAyEAVbe5CzphKqVGgw4c0wgZ3a1RTI/UGHMGHpB8MmGNX6Y=' // fingerprint 821e ab8e 3df6 296f
]

/** How often an open ModDeck checks whether the remote catalog changed. */
export const REMOTE_SYNC_INTERVAL_MS = 30 * 60 * 1000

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
  modLoadCancel: 'mod:load-cancel',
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
  updateInstall: 'update:install',
  remoteState: 'remote:state',
  remoteEvent: 'remote:event',
  remoteRefresh: 'remote:refresh',
  remoteCheckRelease: 'remote:check-release'
} as const
