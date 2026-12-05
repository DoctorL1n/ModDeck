import { useCallback, useEffect, useMemo, useRef, useState, type ReactNode } from 'react'
import { AnimatePresence, motion } from 'motion/react'
import { ChevronLeft, ChevronRight } from 'lucide-react'
import { Capsule, FeaturedCard } from './Capsule'
import { noUnsupportedText, useLibrary, type Entry } from '../state/library'

function Shelf({ title, subtitle, count, children }: { title: string; subtitle: string; count: number; children: ReactNode }): React.JSX.Element {
  const track = useRef<HTMLDivElement>(null)
  const [edges, setEdges] = useState({ start: true, end: true })

  const measure = useCallback(() => {
    const el = track.current
    if (!el) return
    setEdges({ start: el.scrollLeft <= 4, end: el.scrollLeft + el.clientWidth >= el.scrollWidth - 4 })
  }, [])

  useEffect(() => {
    measure()
    const el = track.current
    if (!el) return
    const ro = new ResizeObserver(measure)
    ro.observe(el)
    return () => ro.disconnect()
  }, [measure, count])

  const scroll = (dir: 1 | -1): void => {
    const el = track.current
    if (el) el.scrollBy({ left: dir * el.clientWidth * 0.8, behavior: 'smooth' })
  }

  return (
    <section className="shelf">
      <div className="shelf-head">
        <h2 className="shelf-title">
          {title} <em>({count})</em>
        </h2>
        <div className="shelf-line" />
        <div className="shelf-arrows">
          <button className="shelf-arrow" disabled={edges.start} onClick={() => scroll(-1)}>
            <ChevronLeft size={20} />
          </button>
          <button className="shelf-arrow" disabled={edges.end} onClick={() => scroll(1)}>
            <ChevronRight size={20} />
          </button>
        </div>
      </div>
      <div className="shelf-sub">{subtitle}</div>
      <div className="shelf-track" ref={track} onScroll={measure}>
        {children}
      </div>
    </section>
  )
}

type Filter = 'all' | 'supported' | 'unsupported'
type Sort = 'name' | 'recent' | 'size'

export function Home(): React.JSX.Element {
  const lib = useLibrary()
  const [filter, setFilter] = useState<Filter>('all')
  const [sort, setSort] = useState<Sort>('name')

  const all = useMemo(() => {
    const items: Entry[] = filter === 'all' ? lib.entries : filter === 'supported' ? lib.supported : lib.unsupported
    const sorted = [...items]
    if (sort === 'name') sorted.sort((a, b) => a.game.name.localeCompare(b.game.name, undefined, { sensitivity: 'base' }))
    if (sort === 'recent') sorted.sort((a, b) => (b.game.lastPlayed ?? 0) - (a.game.lastPlayed ?? 0))
    if (sort === 'size') sorted.sort((a, b) => (b.game.sizeOnDisk ?? 0) - (a.game.sizeOnDisk ?? 0))
    return sorted
  }, [lib.entries, lib.supported, lib.unsupported, filter, sort])

  const [featured, ...restSupported] = lib.supported
  const filters: { key: Filter; label: string }[] = [
    { key: 'all', label: 'All' },
    { key: 'supported', label: 'Supported' },
    { key: 'unsupported', label: 'Unsupported' }
  ]

  return (
    <div className="home">
      <Shelf title="Supported" subtitle="Every game ModDeck has a mod for, installed or not" count={lib.supported.length}>
        {featured ? (
          <FeaturedCard entry={featured} />
        ) : (
          <div className="shelf-empty">
            There are no mods yet.
            <br />
            New mods show up here automatically.
          </div>
        )}
        {restSupported.map((e, i) => (
          <Capsule key={e.game.id} entry={e} index={i + 1} />
        ))}
      </Shelf>

      <Shelf title="Unsupported" subtitle="No mod yet - these could get one later" count={lib.unsupported.length}>
        {lib.unsupported.length === 0 && <div className="shelf-empty">{noUnsupportedText(lib.scan)}</div>}
        {lib.unsupported.map((e, i) => (
          <Capsule key={e.game.id} entry={e} index={i} />
        ))}
      </Shelf>

      <section>
        <div className="section-head">
          <h2>
            All games <em>({all.length})</em>
          </h2>
          <div className="chips">
            {filters.map((f) => (
              <button key={f.key} className={`chip ${filter === f.key ? 'active' : ''}`} onClick={() => setFilter(f.key)}>
                {filter === f.key && <motion.span layoutId="home-chip" className="chip-pill" transition={{ type: 'spring', stiffness: 500, damping: 38 }} />}
                <span>{f.label}</span>
              </button>
            ))}
          </div>
          <div className="shelf-line" />
          <select className="select" value={sort} onChange={(e) => setSort(e.target.value as Sort)}>
            <option value="name">Sort: Name</option>
            <option value="recent">Sort: Recently played</option>
            <option value="size">Sort: Size on disk</option>
          </select>
        </div>
        <motion.div layout className="grid">
          <AnimatePresence mode="popLayout">
            {all.map((e) => (
              <motion.div
                key={e.game.id}
                layout
                initial={{ opacity: 0, scale: 0.9 }}
                animate={{ opacity: 1, scale: 1 }}
                exit={{ opacity: 0, scale: 0.9 }}
                transition={{ duration: 0.25 }}
              >
                <Capsule entry={e} />
              </motion.div>
            ))}
          </AnimatePresence>
        </motion.div>
        {all.length === 0 && (
          <div className="grid-empty">
            {filter === 'unsupported'
              ? noUnsupportedText(lib.scan)
              : filter === 'supported'
                ? 'There are no mods yet.'
                : "ModDeck didn't find any games on this PC."}
          </div>
        )}
      </section>
    </div>
  )
}
