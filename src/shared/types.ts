// Types shared by the main process, the preload bridge and the renderer.

export type GameSource = 'steam' | 'epic' | 'gog' | 'local'

export interface GameArt {
  /** Portrait 600x900 capsule (library grid). */
  capsule?: string
  /** Wide hero banner (game page). */
  hero?: string
  /** Transparent logo drawn over the hero. */
  logo?: string
  /** 460x215 header. */
  header?: string
  /** Small square icon (sidebar). */
  icon?: string
}

export interface Game {
  /** Stable id, e.g. `steam:1962890`, `epic:Fortnite`, `gog:1207658924`, `local:<hash>`. */
  id: string
  source: GameSource
  appId?: number
  name: string
  installDir: string
  /** Drive letter the game is on, e.g. `E:`. */
  drive: string
  /** Steam build id, Epic/GOG version string. Used to check if a mod is up to date. */
  buildId?: string
  /** Unix seconds. */
  lastUpdated?: number
  /** Unix seconds. */
  lastPlayed?: number
  sizeOnDisk?: number
  engine?: string
  /** Names of anti-cheat systems detected in the install. ModDeck never injects into these. */
  antiCheat: string[]
  executable?: string
  art: GameArt
  /**
   * Set by the renderer for a game ModDeck has a mod for that isn't on this PC. It's listed under
   * Supported so players see every mod, but there's nothing to load until it's installed.
   */
  notInstalled?: boolean
}

export type ScanPhase = 'drives' | 'steam' | 'drive-scan' | 'epic' | 'gog' | 'analyze' | 'done'

export interface ScanProgress {
  phase: ScanPhase
  message: string
  found: number
  /** 0..1 */
  progress: number
}

export interface ScanResult {
  games: Game[]
  drives: string[]
  durationMs: number
  scannedAt: number
}

export interface GameDetails {
  developers: string[]
  publishers: string[]
  releaseDate?: string
  description?: string
  storeUrl?: string
}

export interface ModFeature {
  name: string
  description: string
  /** `planned` until the feature ships in the mod DLL. */
  status?: 'ready' | 'planned' | 'beta'
}

export interface ModFeatureTab {
  tab: string
  /** lucide icon name hint: shield, music, heart, gamepad, sliders */
  icon?: string
  features: ModFeature[]
}

export interface ModChangelogEntry {
  version: string
  date: string
  notes: string[]
}

export interface ModManifest {
  id: string
  name: string
  version: string
  description: string
  game: {
    name: string
    steamAppId?: number
    /** Executable name of the running game, e.g. `IN HEAT.exe`. */
    processName: string
    /** Inject only after this module is loaded in the game (e.g. `GameAssembly.dll`). */
    waitForModule?: string
    /** Extra wait after the module appears, so the engine finishes starting. */
    injectDelayMs?: number
    /** Graphics APIs the mod's overlay works with. Shown on the game page. */
    graphics?: GameGraphics
  }
  /** Game build the mod was last updated for (Steam build id). */
  supportedBuild?: string
  engine?: string
  /** File name of the mod DLL inside `mods/<id>/bin/`. */
  dll: string
  /** Key that opens the in-game menu. */
  hotkey?: string
  tabs: ModFeatureTab[]
  changelog?: ModChangelogEntry[]
  /** Lowest ModDeck version this mod needs (remote releases; defaults to the first version that downloads mods). */
  minAppVersion?: string
  /** Filled in by the main process. */
  dllPath: string
  /** The mod can be loaded: its DLL is on disk, or (remote releases) it can be downloaded. */
  dllExists: boolean
  /** Where the copy ModDeck uses comes from: the installer, or a signed release downloaded from GitHub. */
  source?: 'bundled' | 'remote'
  /** Set while a remote release isn't on this PC yet. It's downloaded when the player clicks Load. */
  download?: { size: number }
}

export type LoadStep =
  | 'checking'
  | 'downloading'
  | 'launching'
  | 'waiting-process'
  | 'waiting-init'
  | 'injecting'
  | 'done'
  | 'error'

export interface LoadProgress {
  modId: string
  step: LoadStep
  message: string
  pid?: number
}

export interface LoadResult {
  ok: boolean
  code?: string
  message: string
  pid?: number
}

export type GraphicsApi = 'd3d11' | 'd3d12' | 'vulkan' | 'opengl'

export interface GameGraphics {
  /** APIs the mod supports, e.g. `['d3d11', 'd3d12']`. */
  apis: GraphicsApi[]
  /** Launch option that forces a supported API, e.g. `-force-d3d11` for Unity games. */
  launchOption?: string
  /** Extra note for this game, e.g. which API it uses by default. */
  note?: string
}

/** What the running mod reports about the game (written by the mod DLL to %LOCALAPPDATA%\ModDeck\status\<pid>.json). */
export type RendererState = GraphicsApi | 'starting' | 'unknown'

export interface ProcessStatus {
  running: boolean
  pid?: number
  modLoaded: boolean
  /** Graphics API the game is running on, once the mod has seen it. */
  renderer?: RendererState
}

/**
 * Update check. On launch: checking → latest, or downloading → installing (the app quits and the
 * installer restarts it). While open: available (the top bar shows the update button) →
 * downloading (background) → ready ("Restart to update") → installing.
 * disabled = development build or no update feed; error = the check or download failed.
 */
export type UpdatePhase = 'checking' | 'disabled' | 'latest' | 'available' | 'downloading' | 'ready' | 'installing' | 'error'

export interface UpdateState {
  phase: UpdatePhase
  /** The newer version, once one is found. */
  version?: string
  received?: number
  total?: number
  /** A download started from the top bar, not the launch-time one shown on the splash. */
  background?: boolean
  message?: string
}

export interface AppInfo {
  version: string
  isPackaged: boolean
  electron: string
  /** e.g. "Windows 11 (10.0.26300)", sent with app bug reports. */
  os: string
}

/** A game found by the Steam store search (or looked up from a pasted Steam/SteamDB link). */
export interface SteamSearchResult {
  appId: number
  name: string
  /** Small 231x87 capsule from the search API, when there is one. */
  image?: string
  /** False for soundtracks, DLC, demos and other non-game store items. */
  isGame: boolean
}

export interface AuthCallback {
  code?: string
  error?: string
}

/** API exposed to the renderer as `window.moddeck`. */
export interface ModDeckApi {
  appInfo(): Promise<AppInfo>
  scan(): Promise<ScanResult>
  onScanProgress(cb: (p: ScanProgress) => void): () => void
  getDetails(appIds: number[]): Promise<Record<number, GameDetails>>
  listMods(): Promise<ModManifest[]>
  loadMod(modId: string): Promise<LoadResult>
  onLoadProgress(cb: (p: LoadProgress) => void): () => void
  /** Stops waiting for the game while a mod loads. False once it's being injected. */
  cancelLoad(modId: string): Promise<boolean>
  modStatus(modId: string): Promise<ProcessStatus>
  openExternal(url: string): Promise<void>
  openGameFolder(gameId: string): Promise<void>
  /** Searches the Steam store by name, or looks up a pasted app id / Steam / SteamDB link. */
  searchSteam(query: string): Promise<SteamSearchResult[]>
  update: {
    state(): Promise<UpdateState>
    onState(cb: (s: UpdateState) => void): () => void
    /** Stops the launch-time download and opens the app (the top bar then offers the update). */
    skip(): Promise<void>
    /** Downloads the newer version in the background. */
    download(): Promise<void>
    /** Runs the downloaded installer; ModDeck closes and reopens updated. */
    install(): Promise<void>
  }
  auth: {
    /** Starts the local callback listener and returns the redirect URL for Supabase. */
    begin(): Promise<string>
    onCallback(cb: (r: AuthCallback) => void): () => void
  }
  /** Remote mod releases and news, synced from Supabase by the main process. */
  remote: {
    state(): Promise<RemoteState>
    onState(cb: (s: RemoteState) => void): () => void
    /** Checks now. ModDeck also checks at startup and every 30 minutes. */
    refresh(): Promise<RemoteState>
    /** Owner Panel: checks a release.json (signature, the file on GitHub, its SHA-256) before it's added. */
    checkRelease(json: string): Promise<ReleaseCheck>
  }
}

// ---- Remote mods and news ---------------------------------------------------

export type ChangeType = 'new' | 'updated' | 'fixed'

export interface NewsChange {
  type: ChangeType
  text: string
}

/** A published changelog entry (Supabase `changelog_entries`). `modId` null = news about ModDeck. */
export interface NewsEntry {
  id: number
  modId: string | null
  version: string | null
  title: string
  summary: string | null
  changes: NewsChange[]
  publishedAt: string
}

/**
 * Sync with Supabase. disabled = online features not configured; offline = the last check failed,
 * so ModDeck uses what it downloaded before.
 */
export type RemotePhase = 'disabled' | 'syncing' | 'ok' | 'offline'

export interface RemoteState {
  phase: RemotePhase
  /** Last successful check. */
  syncedAt?: number
  message?: string
  news: NewsEntry[]
  /** Bumps whenever the mod list may have changed (new releases, a finished download). */
  modsRevision: number
}

/** A release.json checked by the main process, ready for the owner to add. */
export interface ReleaseCheck {
  ok: boolean
  message: string
  release?: {
    modId: string
    name: string
    version: string
    gameAppId: number | null
    size: number
    sha256: string
    url: string
    minAppVersion: string
    /** Notes for this version from the mod's changelog, to start a News entry from. */
    notes: string[]
    record: string
    signature: string
  }
}

/** A `mod_releases` row as the Owner Panel lists it. */
export interface ModReleaseRow {
  id: number
  mod_id: string
  version: string
  file_size: number
  sha256: string
  file_url: string
  is_published: boolean
  revoked: boolean
  created_at: string
  published_at: string | null
}

/** A `changelog_entries` row as the Owner Panel edits it. */
export interface ChangelogRow {
  id: number
  mod_id: string | null
  version: string | null
  title: string
  summary: string | null
  changes: NewsChange[]
  is_published: boolean
  published_at: string | null
  created_at: string
  updated_at: string
}

// ---- Online (Supabase) rows -------------------------------------------------

export type ModStatus = 'working' | 'testing' | 'updating' | 'broken'

export interface OnlineMod {
  id: string
  game_app_id: number | null
  name: string
  status: ModStatus
  supported_build: string | null
  mod_version: string | null
  notes: string | null
  updated_at: string
}

export interface Profile {
  id: string
  discord_id: string | null
  username: string | null
  display_name: string | null
  avatar_url: string | null
  role: 'user' | 'owner'
}

export type ReportCategory = 'wont_load' | 'crash' | 'feature_broken' | 'other'
export type ReportStatus = 'open' | 'investigating' | 'fixed' | 'wont_fix'

export interface Report {
  id: number
  mod_id: string
  user_id: string
  game_build: string | null
  mod_version: string | null
  loader_version: string | null
  category: ReportCategory
  feature: string | null
  message: string
  status: ReportStatus
  owner_note: string | null
  created_at: string
  updated_at: string
  reporter?: Pick<Profile, 'username' | 'display_name' | 'avatar_url'> | null
}

export type PublicProfile = Pick<Profile, 'username' | 'display_name' | 'avatar_url'>

export type RequestStatus = 'open' | 'planned' | 'in_progress' | 'added' | 'declined'

/** One requested game. `votes` counts everyone who asked for it (kept by the server). */
export interface ModRequest {
  app_id: number
  name: string
  status: RequestStatus
  owner_note: string | null
  votes: number
  created_by: string | null
  created_at: string
  updated_at: string
}

export interface ModRequestVote {
  app_id: number
  user_id: string
  message: string | null
  created_at: string
  voter?: PublicProfile | null
}

export type AppReportCategory = 'bug' | 'crash' | 'scan' | 'login' | 'visual' | 'idea'

/** A bug report about ModDeck itself (not about a mod). */
export interface AppReport {
  id: number
  user_id: string
  category: AppReportCategory
  message: string
  app_version: string | null
  os_version: string | null
  screen: string | null
  status: ReportStatus
  owner_note: string | null
  created_at: string
  updated_at: string
  reporter?: PublicProfile | null
}
