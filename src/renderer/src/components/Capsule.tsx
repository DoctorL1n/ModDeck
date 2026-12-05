import { useState } from 'react'
import { motion } from 'motion/react'
import { ShieldAlert } from 'lucide-react'
import { Art } from './Brand'
import { LoadButton } from './LoadButton'
import type { Entry } from '../state/library'
import { useNav } from '../state/nav'
import { useOnline } from '../state/online'
import { modHealth } from '../lib/health'

const spring = { type: 'spring', stiffness: 320, damping: 24 } as const

/** Portrait library tile, like Steam's grid. */
export function Capsule({ entry, index = 0 }: { entry: Entry; index?: number }): React.JSX.Element {
  const { openGame } = useNav()
  const online = useOnline()
  const { game, mod } = entry
  const health = mod ? modHealth(mod, game, online.mods[mod.id], online.modsLoaded) : null

  return (
    <motion.div
      className={`capsule ${mod ? 'supported' : 'unsupported'} ${game.notInstalled ? 'missing' : ''}`}
      initial={{ opacity: 0, y: 18 }}
      animate={{ opacity: 1, y: 0, transition: { delay: Math.min(index, 14) * 0.04, duration: 0.4 } }}
      whileHover={{ y: -6, scale: 1.03, transition: spring }}
      whileTap={{ scale: 0.98 }}
      onClick={() => openGame(game.id)}
    >
      <Art src={game.art.capsule} title={game.name} className="capsule-art" />
      <div className="capsule-shine" />
      {game.notInstalled ? (
        <div className="capsule-badge tone-gray">
          <span className="dot" />
          <span className="text">Not installed</span>
        </div>
      ) : (
        health && (
          <div className={`capsule-badge tone-${health.tone}`}>
            <span className="dot" />
            <span className="text">{health.label}</span>
          </div>
        )
      )}
      {game.antiCheat.length > 0 && (
        <div className="capsule-ac" title={`Protected by ${game.antiCheat.join(', ')}`}>
          <ShieldAlert size={14} />
        </div>
      )}
      <div className="capsule-hover">
        <div className="capsule-name">{game.name}</div>
        {mod ? <LoadButton entry={entry} variant="capsule" /> : <span className="capsule-nomod">{game.antiCheat.length ? 'Anti-cheat protected' : 'No mod yet'}</span>}
      </div>
    </motion.div>
  )
}

/** Wide first tile of the Supported shelf: hero art, logo, big load button and mod status. */
export function FeaturedCard({ entry }: { entry: Entry }): React.JSX.Element {
  const { openGame } = useNav()
  const online = useOnline()
  const { game, mod } = entry
  const health = mod ? modHealth(mod, game, online.mods[mod.id], online.modsLoaded) : null
  const [logoOk, setLogoOk] = useState(true)

  return (
    <motion.div
      className="featured"
      initial={{ opacity: 0, y: 18 }}
      animate={{ opacity: 1, y: 0 }}
      whileHover={{ y: -6, transition: spring }}
      onClick={() => openGame(game.id)}
    >
      <div className="featured-art">
        <Art src={game.art.hero ?? game.art.header} title={game.name} showTitle={false} className="bg" />
        {game.art.logo && logoOk ? (
          <img className="featured-logo" src={game.art.logo} alt="" onError={() => setLogoOk(false)} draggable={false} />
        ) : (
          // Newer Steam games have no logo on Steam's CDN: show the name instead.
          <div className="featured-name">{game.name}</div>
        )}
      </div>
      <div className="featured-bar">
        <LoadButton entry={entry} variant="square" />
        <div className="featured-meta">
          <span className="meta-k">Mod status</span>
          {health && (
            <span className="meta-v">
              <span className={`dot tone-${health.tone}`} /> {health.label}
            </span>
          )}
          <span className="meta-sub">
            {game.notInstalled ? 'Not installed on this PC' : `Updated for build ${health?.supportedBuild ?? '—'}`}
            {health?.buildMatches === true && ' · up to date'}
          </span>
        </div>
      </div>
    </motion.div>
  )
}
