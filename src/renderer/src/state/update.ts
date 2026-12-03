import { useEffect, useState } from 'react'
import type { UpdateState } from '@shared/types'

/** The launch-time update check, as the main process reports it. */
export function useUpdateState(): UpdateState {
  const [state, setState] = useState<UpdateState>({ phase: 'checking' })
  useEffect(() => {
    let live = true
    let gotEvent = false
    const off = window.moddeck.update.onState((s) => {
      gotEvent = true
      if (live) setState(s)
    })
    void window.moddeck.update.state().then((s) => {
      if (live && !gotEvent) setState(s)
    })
    return () => {
      live = false
      off()
    }
  }, [])
  return state
}

/** True while the splash should stay up for the launch-time update (checking, downloading or installing). */
export function updateBusy(s: UpdateState): boolean {
  return s.phase === 'checking' || (s.phase === 'downloading' && !s.background) || s.phase === 'installing'
}
