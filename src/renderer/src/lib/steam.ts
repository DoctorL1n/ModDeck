import { MEDIA_SCHEME } from '@shared/constants'
import type { ModRequest, RequestStatus } from '@shared/types'

/** Steam artwork for any app id, served (and cached) by the main process. */
export const steamArt = (appId: number, kind: 'capsule' | 'header' | 'hero' | 'logo' | 'icon'): string => `${MEDIA_SCHEME}://steam/${appId}/${kind}`
export const steamStoreUrl = (appId: number): string => `https://store.steampowered.com/app/${appId}/`
export const steamDbUrl = (appId: number): string => `https://steamdb.info/app/${appId}/`

export const REQUEST_STATUS: Record<RequestStatus, { label: string; tone: string; hint: string }> = {
  open: { label: 'Requested', tone: 'blue', hint: 'Waiting for the mod author to look at it.' },
  planned: { label: 'Planned', tone: 'violet', hint: 'The mod author plans to make this mod.' },
  in_progress: { label: 'In progress', tone: 'amber', hint: 'This mod is being made right now.' },
  added: { label: 'Added', tone: 'green', hint: 'This mod is in ModDeck.' },
  declined: { label: 'Declined', tone: 'gray', hint: "The mod author won't make this mod." }
}

export const REQUEST_STATUSES = Object.keys(REQUEST_STATUS) as RequestStatus[]

export const isActiveRequest = (r: ModRequest): boolean => r.status !== 'added' && r.status !== 'declined'
