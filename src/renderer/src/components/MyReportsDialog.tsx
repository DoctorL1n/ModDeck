import { useEffect, useState } from 'react'
import { motion } from 'motion/react'
import { Flag, Loader2 } from 'lucide-react'
import type { AppReport, Report, ReportStatus } from '@shared/types'
import { Modal } from './Modal'
import { Logo } from './Brand'
import { useOnline } from '../state/online'
import { timeAgo } from '../lib/format'
import { CATEGORIES } from './ReportDialog'
import { APP_CATEGORIES } from './AppBugDialog'

export const REPORT_STATUS: Record<ReportStatus, { label: string; tone: string }> = {
  open: { label: 'Open', tone: 'blue' },
  investigating: { label: 'Investigating', tone: 'amber' },
  fixed: { label: 'Fixed', tone: 'green' },
  wont_fix: { label: "Won't fix", tone: 'gray' }
}

type Item = { kind: 'mod'; r: Report } | { kind: 'app'; r: AppReport }

export function MyReportsDialog({ open, onClose }: { open: boolean; onClose(): void }): React.JSX.Element {
  const online = useOnline()
  const [items, setItems] = useState<Item[] | null>(null)
  const [error, setError] = useState('')

  useEffect(() => {
    if (!open) return
    setItems(null)
    setError('')
    Promise.all([online.myReports(), online.myAppReports()]).then(
      ([mods, apps]) =>
        setItems(
          [...mods.map((r): Item => ({ kind: 'mod', r })), ...apps.map((r): Item => ({ kind: 'app', r }))].sort((a, b) =>
            b.r.created_at.localeCompare(a.r.created_at)
          )
        ),
      (e: Error) => setError(e.message)
    )
  }, [open, online.myReports, online.myAppReports, online.reportsVersion, online.appReportsVersion])

  return (
    <Modal open={open} onClose={onClose} title="My reports" icon={<Flag size={18} />} width={620}>
      {error && <div className="form-error">{error}</div>}
      {!items && !error && (
        <div className="login-gate">
          <Loader2 className="spin" />
        </div>
      )}
      {items?.length === 0 && <div className="empty-state">You haven't sent any reports yet.</div>}
      <div className="reports">
        {items?.map((it, i) => {
          const s = REPORT_STATUS[it.r.status]
          return (
            <motion.div
              key={`${it.kind}-${it.r.id}`}
              className="report"
              initial={{ opacity: 0, y: 10 }}
              animate={{ opacity: 1, y: 0, transition: { delay: Math.min(i, 12) * 0.04 } }}
            >
              <div className="report-head">
                <span className={`status-opt small active tone-${s.tone}`}>{s.label}</span>
                {it.kind === 'mod' ? (
                  <>
                    <strong>{it.r.mod_id}</strong>
                    <span className="muted">{CATEGORIES.find((c) => c.key === it.r.category)?.label}</span>
                  </>
                ) : (
                  <>
                    <strong className="inline-brand">
                      <Logo size={16} /> ModDeck
                    </strong>
                    <span className="muted">{APP_CATEGORIES.find((c) => c.key === it.r.category)?.label}</span>
                  </>
                )}
                <span className="muted" style={{ marginLeft: 'auto' }}>
                  {timeAgo(it.r.created_at)}
                </span>
              </div>
              <div className="report-msg">{it.r.message}</div>
              <div className="meta-chips">
                {it.kind === 'mod' ? (
                  <>
                    <span className="meta-chip">Game build {it.r.game_build ?? '?'}</span>
                    {it.r.feature && <span className="meta-chip">{it.r.feature}</span>}
                  </>
                ) : (
                  <>
                    <span className="meta-chip">ModDeck v{it.r.app_version ?? '?'}</span>
                    {it.r.screen && <span className="meta-chip">{it.r.screen}</span>}
                  </>
                )}
              </div>
              {it.r.owner_note && (
                <div className="owner-note">
                  Reply from {it.kind === 'mod' ? 'the mod author' : 'the ModDeck team'}: {it.r.owner_note}
                </div>
              )}
            </motion.div>
          )
        })}
      </div>
    </Modal>
  )
}
