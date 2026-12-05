import type { Game, ModManifest, ModStatus, OnlineMod } from '@shared/types'

export type Tone = 'green' | 'amber' | 'red' | 'blue' | 'gray'

export interface Health {
  tone: Tone
  label: string
  detail: string
  /** Build the mod was last updated for. */
  supportedBuild?: string
  /** undefined when either build is unknown. */
  buildMatches?: boolean
}

/**
 * Combines the owner-set online status, whether the DLL exists, and the installed game build.
 * `statusesLoaded`: the statuses were read from the server, so a missing `online` row means the author
 * hasn't published a status for this mod yet (rather than ModDeck being offline).
 */
export function modHealth(mod: ModManifest, game: Game, online?: OnlineMod, statusesLoaded = false): Health {
  const supportedBuild = online?.supported_build || mod.supportedBuild
  const buildMatches = supportedBuild && game.buildId ? supportedBuild === game.buildId : undefined
  const base = { supportedBuild, buildMatches }

  if (online?.status === 'broken') {
    return { ...base, tone: 'red', label: 'Not working', detail: 'This mod is broken on the current game version. A fix is being worked on.' }
  }
  if (online?.status === 'updating') {
    return { ...base, tone: 'amber', label: 'Updating', detail: 'The mod is being updated for the latest game version.' }
  }
  if (!mod.dllExists) {
    return { ...base, tone: 'gray', label: 'In development', detail: 'This mod is still being built. It will be loadable once the first version ships.' }
  }
  if (buildMatches === false) {
    return {
      ...base,
      tone: 'amber',
      label: 'Game updated',
      detail: `The mod was made for build ${supportedBuild}, but you have build ${game.buildId}. It may not work until it's updated.`
    }
  }
  if (online?.status === 'testing') {
    return { ...base, tone: 'blue', label: 'Testing', detail: 'This version is in testing. Please report anything that breaks.' }
  }
  if (!online && statusesLoaded) {
    return {
      ...base,
      tone: 'gray',
      label: 'Status not set',
      detail: "The mod author hasn't marked this mod as working yet. You can still load it. Please report anything that breaks."
    }
  }
  return { ...base, tone: 'green', label: 'Working', detail: 'Up to date with your game version.' }
}

export interface LoadBlock {
  status: 'testing' | 'broken'
  /** Short label for the load button. */
  label: string
  detail: string
}

/**
 * While the owner marks a mod Testing or Broken, only the owner can load it. Everyone else gets the
 * reason. Unknown status (offline, not published yet) doesn't block.
 */
export function loadBlock(online: OnlineMod | undefined, isOwner: boolean): LoadBlock | null {
  if (isOwner || !online) return null
  if (online.status === 'testing') {
    return {
      status: 'testing',
      label: 'IN TESTING',
      detail: "The mod author is testing this version. You'll be able to load it once it's marked Working."
    }
  }
  if (online.status === 'broken') {
    return {
      status: 'broken',
      label: 'NOT WORKING',
      detail: "This mod doesn't work with the current game version, so it can't be loaded until it's fixed."
    }
  }
  return null
}

/** Statuses during which only the owner can load a mod. */
export const OWNER_ONLY_STATUSES: ModStatus[] = ['testing', 'broken']

export const STATUS_META: Record<ModStatus, { label: string; tone: Tone }> = {
  working: { label: 'Working', tone: 'green' },
  testing: { label: 'Testing', tone: 'blue' },
  updating: { label: 'Updating', tone: 'amber' },
  broken: { label: 'Broken', tone: 'red' }
}
