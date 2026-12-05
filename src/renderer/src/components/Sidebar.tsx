import { useMemo } from 'react'
import { AnimatePresence, motion } from 'motion/react'
import { Download, FileText, HardDrive, LayoutGrid, RefreshCw, Search, ShieldAlert } from 'lucide-react'
import { Art } from './Brand'
import { openWhatsNew } from './WhatsNew'
import { noUnsupportedText, useLibrary } from '../state/library'
import { useNav, type SideTab } from '../state/nav'
import { useOnline } from '../state/online'
import { modHealth } from '../lib/health'

export function Sidebar(): React.JSX.Element {
  const lib = useLibrary()
  const nav = useNav()
  const online = useOnline()

  const source = nav.sideTab === 'supported' ? lib.supported : lib.unsupported
  const list = useMemo(() => {
    const q = nav.query.trim().toLowerCase()
    const items = q ? source.filter((e) => e.game.name.toLowerCase().includes(q)) : source
    return [...items].sort((a, b) => a.game.name.localeCompare(b.game.name, undefined, { sensitivity: 'base' }))
  }, [source, nav.query])

  const tabs: { key: SideTab; label: string; count: number }[] = [
    { key: 'supported', label: 'Supported', count: lib.supported.length },
    { key: 'unsupported', label: 'Unsupported', count: lib.unsupported.length }
  ]
  const activeId = nav.view.name === 'game' ? nav.view.id : null

  return (
    <aside className="sidebar">
      <button className={`side-home ${nav.view.name === 'home' ? 'active' : ''}`} onClick={nav.goHome}>
        <LayoutGrid size={17} /> Home
      </button>

      <label className="side-search">
        <Search size={15} />
        <input placeholder="Search games" value={nav.query} onChange={(e) => nav.setQuery(e.target.value)} />
      </label>

      <div className="segmented">
        {tabs.map((t) => (
          <button key={t.key} className={nav.sideTab === t.key ? 'active' : ''} onClick={() => nav.setSideTab(t.key)}>
            {nav.sideTab === t.key && <motion.span layoutId="side-seg" className="seg-pill" transition={{ type: 'spring', stiffness: 500, damping: 38 }} />}
            <span className="seg-label">
              {t.label} <em>{t.count}</em>
            </span>
          </button>
        ))}
      </div>

      <div className="side-section">{nav.sideTab === 'supported' ? 'Mods available' : 'No mod yet'}</div>

      <div className="side-list">
        <AnimatePresence mode="popLayout" initial={false}>
          {list.map((e, i) => {
            const health = e.mod ? modHealth(e.mod, e.game, online.mods[e.mod.id], online.modsLoaded) : null
            return (
              <motion.button
                layout
                key={`${nav.sideTab}-${e.game.id}`}
                className={`side-item ${activeId === e.game.id ? 'active' : ''} ${e.game.notInstalled ? 'missing' : ''}`}
                onClick={() => nav.openGame(e.game.id)}
                initial={{ opacity: 0, x: -14 }}
                animate={{ opacity: 1, x: 0, transition: { delay: Math.min(i, 20) * 0.018 } }}
                exit={{ opacity: 0, x: -14, transition: { duration: 0.12 } }}
              >
                <Art src={e.game.art.icon ?? e.game.art.capsule} title={e.game.name} className="side-icon" initial />
                <span className="side-name">{e.game.name}</span>
                {e.game.notInstalled ? (
                  <span className="side-missing" title="Not installed">
                    <Download size={13} />
                  </span>
                ) : (
                  health && <span className={`dot tone-${health.tone}`} title={health.label} />
                )}
                {e.game.antiCheat.length > 0 && <ShieldAlert size={14} className="tone-amber" />}
              </motion.button>
            )
          })}
        </AnimatePresence>
        {list.length === 0 && (
          <div className="side-empty">
            {nav.query
              ? 'No games match your search.'
              : nav.sideTab === 'supported'
                ? 'There are no mods yet.'
                : noUnsupportedText(lib.scan)}
          </div>
        )}
      </div>

      <div className="side-footer">
        <span className="info" title={lib.scan?.drives.join(', ')}>
          <HardDrive size={14} />
          {lib.scan ? `${lib.scan.drives.join(' ')} · ${lib.scan.games.length} ${lib.scan.games.length === 1 ? 'game' : 'games'}` : 'Scanning…'}
        </span>
        <button className="icon-btn" title="Changelog: what's new in ModDeck" onClick={openWhatsNew}>
          <FileText size={15} />
        </button>
        <button className="icon-btn" title="Rescan drives" onClick={() => void lib.rescan()} disabled={lib.scanning}>
          <RefreshCw size={15} className={lib.scanning ? 'spin' : ''} />
        </button>
      </div>
    </aside>
  )
}
