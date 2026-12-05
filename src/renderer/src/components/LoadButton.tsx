import { useEffect, useState } from 'react'
import { AnimatePresence, motion } from 'motion/react'
import { Ban, Check, Download, FlaskConical, Hammer, Loader2, Play, ShieldAlert, X } from 'lucide-react'
import type { LoadStep } from '@shared/types'
import type { Entry } from '../state/library'
import { useLoader } from '../state/loader'
import { useOnline } from '../state/online'
import { loadBlock } from '../lib/health'
import { formatBytes } from '../lib/format'

const STEP_LABEL: Partial<Record<LoadStep, string>> = {
  checking: 'CHECKING…',
  downloading: 'DOWNLOADING…',
  launching: 'STARTING GAME…',
  'waiting-process': 'WAITING FOR GAME…',
  'waiting-init': 'GAME LOADING…',
  injecting: 'INJECTING…'
}

type Variant = 'hero' | 'square' | 'capsule'
type Kind = 'idle' | 'busy' | 'loaded' | 'error' | 'disabled' | 'install'

export function useLoadButtonState(entry: Entry): { kind: Kind; label: string; Icon: typeof Play; hint: string } {
  const { states, statuses } = useLoader()
  const online = useOnline()
  const { game, mod } = entry
  const st = mod ? states[mod.id] : undefined
  const ps = mod ? statuses[mod.id] : undefined
  const [errorFlash, setErrorFlash] = useState(false)

  useEffect(() => {
    if (st?.step !== 'error') return
    setErrorFlash(true)
    const t = setTimeout(() => setErrorFlash(false), 2600)
    return () => clearTimeout(t)
  }, [st?.step, st?.updatedAt])

  if (!mod) {
    return game.antiCheat.length
      ? { kind: 'disabled', label: 'PROTECTED', Icon: ShieldAlert, hint: 'Anti-cheat protected games are never modded.' }
      : { kind: 'disabled', label: 'NO MOD YET', Icon: Ban, hint: 'There is no mod for this game yet.' }
  }
  if (game.notInstalled) {
    return game.appId
      ? { kind: 'install', label: 'GET ON STEAM', Icon: Download, hint: `${game.name} isn't installed. Opens it in Steam, where you can install or buy it.` }
      : { kind: 'disabled', label: 'NOT INSTALLED', Icon: Ban, hint: `${game.name} isn't installed on this PC.` }
  }
  if (!mod.dllExists) return { kind: 'disabled', label: 'IN DEVELOPMENT', Icon: Hammer, hint: 'The mod is still being built.' }
  if (st && st.step !== 'done' && st.step !== 'error') {
    return { kind: 'busy', label: STEP_LABEL[st.step] ?? 'WORKING…', Icon: Loader2, hint: st.message }
  }
  if (errorFlash) return { kind: 'error', label: 'FAILED', Icon: X, hint: st?.message ?? '' }
  if (ps?.modLoaded) return { kind: 'loaded', label: 'LOADED', Icon: Check, hint: `Running. Press ${mod.hotkey ?? 'INSERT'} in-game.` }
  const block = loadBlock(online.mods[mod.id], online.isOwner)
  if (block) return { kind: 'disabled', label: block.label, Icon: block.status === 'testing' ? FlaskConical : Ban, hint: block.detail }
  const download = mod.download ? `Downloads the mod (${formatBytes(mod.download.size)}) first. ` : ''
  return { kind: 'idle', label: 'LOAD MOD', Icon: Play, hint: download + (ps?.running ? 'Game is running - inject now.' : 'Starts the game and loads the mod.') }
}

export function LoadButton({ entry, variant = 'hero' }: { entry: Entry; variant?: Variant }): React.JSX.Element {
  const { load } = useLoader()
  const { kind, label, Icon, hint } = useLoadButtonState(entry)
  const sizeClass = variant === 'capsule' ? 'capsule-size' : variant
  const iconSize = variant === 'square' ? 30 : variant === 'capsule' ? 14 : 20

  return (
    <motion.button
      className={`loadbtn ${sizeClass} ${kind}`}
      title={hint}
      disabled={kind === 'disabled' || kind === 'busy'}
      onClick={(e) => {
        e.stopPropagation()
        if (kind === 'install' && entry.game.appId) void window.moddeck.openExternal(`steam://store/${entry.game.appId}`)
        else if (entry.mod && (kind === 'idle' || kind === 'error')) void load(entry.mod.id)
      }}
      whileTap={kind === 'idle' || kind === 'install' ? { scale: 0.96 } : undefined}
      animate={kind === 'error' ? { x: [0, -8, 8, -5, 5, 0] } : { x: 0 }}
      transition={{ duration: 0.4 }}
    >
      <AnimatePresence mode="wait" initial={false}>
        <motion.span
          key={label}
          className="loadbtn-label"
          initial={{ y: 16, opacity: 0 }}
          animate={{ y: 0, opacity: 1 }}
          exit={{ y: -16, opacity: 0 }}
          transition={{ duration: 0.18 }}
        >
          <Icon size={iconSize} className={kind === 'busy' ? 'spin' : ''} fill={Icon === Play ? 'currentColor' : 'none'} />
          {variant !== 'square' && label}
        </motion.span>
      </AnimatePresence>
    </motion.button>
  )
}
