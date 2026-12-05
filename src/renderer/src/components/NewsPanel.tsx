import { useEffect, useState } from 'react'
import { Bell, RefreshCw, WifiOff } from 'lucide-react'
import type { ChangeType, NewsEntry } from '@shared/types'
import { Modal } from './Modal'
import { useRemote } from '../state/remote'
import { useLibrary } from '../state/library'
import { timeAgo } from '../lib/format'

export const CHANGE_LABEL: Record<ChangeType, string> = { new: 'New', updated: 'Updated', fixed: 'Fixed' }

function NewsItem({ entry, fresh, modName }: { entry: NewsEntry; fresh: boolean; modName?: string }): React.JSX.Element {
  return (
    <div className={`news-item ${fresh ? 'fresh' : ''}`}>
      <div className="news-head">
        {fresh && <span className="news-dot" title="New since you last looked" />}
        <h4>{entry.title}</h4>
        <span className="muted news-date">{timeAgo(entry.publishedAt)}</span>
      </div>
      {(modName || entry.version) && (
        <div className="news-meta">
          {modName ?? 'ModDeck'}
          {entry.version ? ` · v${entry.version}` : ''}
        </div>
      )}
      {entry.summary && <p className="news-summary">{entry.summary}</p>}
      {entry.changes.length > 0 && (
        <ul className="news-changes">
          {entry.changes.map((c, i) => (
            <li key={i}>
              <span className={`news-tag ${c.type}`}>{CHANGE_LABEL[c.type]}</span>
              <span>{c.text}</span>
            </li>
          ))}
        </ul>
      )}
    </div>
  )
}

/** Bell in the title bar: news and mod updates published from the Owner Panel. */
export function NewsButton(): React.JSX.Element {
  const remote = useRemote()
  const { mods } = useLibrary()
  const [open, setOpen] = useState(false)
  // Which entries were new when the panel opened; they stay highlighted while it's open.
  const [freshIds, setFreshIds] = useState<Set<number>>(new Set())
  const { state, unseen } = remote

  useEffect(() => {
    if (!open) return
    setFreshIds(new Set(unseen.map((n) => n.id)))
    remote.markSeen()
    // Only when the panel opens.
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [open])

  const modName = (id: string | null): string | undefined => (id ? (mods.find((m) => m.id === id)?.name ?? id) : undefined)
  const checking = state.phase === 'syncing'

  return (
    <>
      <button className="titlebar-icon news-bell" title={unseen.length ? `${unseen.length} new` : 'News and mod updates'} onClick={() => setOpen(true)}>
        <Bell size={17} />
        {unseen.length > 0 && <span className="count-pill news-count">{unseen.length > 9 ? '9+' : unseen.length}</span>}
      </button>
      <Modal
        open={open}
        onClose={() => setOpen(false)}
        title="News and mod updates"
        icon={<Bell size={18} className="tone-blue" />}
        width={620}
        footer={
          <>
            <span className="grow muted news-sync">
              {state.phase === 'offline' ? (
                <>
                  <WifiOff size={13} /> {state.message}
                </>
              ) : state.phase === 'disabled' ? (
                'Online features are not set up in this build.'
              ) : state.syncedAt ? (
                `Checked ${timeAgo(new Date(state.syncedAt).toISOString())}`
              ) : (
                'Checking…'
              )}
            </span>
            {state.phase !== 'disabled' && (
              <button className="btn sm" disabled={checking} onClick={() => void remote.refresh()}>
                <RefreshCw size={14} className={checking ? 'spin' : ''} /> Check now
              </button>
            )}
          </>
        }
      >
        {state.news.length === 0 ? (
          <div className="empty-state">No news yet. New mods and mod updates show up here.</div>
        ) : (
          <div className="news-list">
            {state.news.map((n) => (
              <NewsItem key={n.id} entry={n} fresh={freshIds.has(n.id)} modName={modName(n.modId)} />
            ))}
          </div>
        )}
      </Modal>
    </>
  )
}
