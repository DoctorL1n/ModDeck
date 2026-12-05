import { Fragment, useEffect } from 'react'
import { AnimatePresence, motion } from 'motion/react'
import { Check, Loader2, Minus, X } from 'lucide-react'
import type { LoadStep } from '@shared/types'
import { useLoader } from '../state/loader'

const ALL_STEPS: { key: LoadStep; label: string }[] = [
  { key: 'checking', label: 'Check files' },
  { key: 'downloading', label: 'Download' },
  { key: 'launching', label: 'Start game' },
  { key: 'waiting-process', label: 'Wait for game' },
  { key: 'waiting-init', label: 'Engine ready' },
  { key: 'injecting', label: 'Inject' },
  { key: 'done', label: 'Ready' }
]

type StepState = 'pending' | 'active' | 'done' | 'skipped' | 'failed'

/** Animated step timeline shown under the action bar while a mod loads. */
export function LoadPanel({ modId }: { modId: string }): React.JSX.Element {
  const { states, cancel, dismiss } = useLoader()
  const st = states[modId]
  // The download step only shows for remote mods that needed one.
  const STEPS = ALL_STEPS.filter((s) => s.key !== 'downloading' || st?.history.includes('downloading'))

  // Collapse a few seconds after success.
  useEffect(() => {
    if (st?.step !== 'done') return
    const t = setTimeout(() => dismiss(modId), 6000)
    return () => clearTimeout(t)
  }, [st?.step, st?.updatedAt, modId, dismiss])

  let stepStates: StepState[] = []
  if (st) {
    const failed = st.step === 'error'
    const lastReal = [...st.history].reverse().find((h) => h !== 'error') ?? 'checking'
    const currentIdx = failed ? STEPS.findIndex((s) => s.key === lastReal) : STEPS.findIndex((s) => s.key === st.step)
    stepStates = STEPS.map((s, i) => {
      if (i < currentIdx) return st.history.includes(s.key) ? 'done' : 'skipped'
      if (i === currentIdx) return failed ? 'failed' : st.step === 'done' ? 'done' : 'active'
      return 'pending'
    })
  }

  return (
    <AnimatePresence>
      {st && (
        <motion.div
          className="loadpanel"
          initial={{ height: 0, opacity: 0 }}
          animate={{ height: 'auto', opacity: 1 }}
          exit={{ height: 0, opacity: 0 }}
          transition={{ duration: 0.35, ease: [0.22, 1, 0.36, 1] }}
        >
          <div className="loadpanel-inner">
            <div className="loadsteps">
              {STEPS.map((s, i) => {
                const state = stepStates[i]
                return (
                  <Fragment key={s.key}>
                    {i > 0 && (
                      <div className="ls-line">
                        <motion.div
                          className="ls-line-fill"
                          initial={false}
                          animate={{ scaleX: state === 'pending' ? 0 : 1 }}
                          transition={{ duration: 0.4 }}
                        />
                      </div>
                    )}
                    <div className={`ls-step ${state}`}>
                      <motion.span className="ls-icon" animate={state === 'active' ? { scale: [1, 1.12, 1] } : { scale: 1 }} transition={{ repeat: state === 'active' ? Infinity : 0, duration: 1.2 }}>
                        {state === 'done' && <Check size={13} strokeWidth={3} />}
                        {state === 'active' && <Loader2 size={13} className="spin" />}
                        {state === 'failed' && <X size={13} strokeWidth={3} />}
                        {state === 'skipped' && <Minus size={13} />}
                      </motion.span>
                      {s.label}
                    </div>
                  </Fragment>
                )
              })}
            </div>
            <div className={`ls-foot ${st.step === 'error' ? 'error' : ''}`}>
              <span className="grow">{st.message}</span>
              {(st.step === 'launching' || st.step === 'waiting-process' || st.step === 'waiting-init') && (
                <button className="btn sm" onClick={() => cancel(modId)}>
                  Cancel
                </button>
              )}
              {(st.step === 'error' || st.step === 'done') && (
                <button className="btn sm" onClick={() => dismiss(modId)}>
                  Dismiss
                </button>
              )}
            </div>
          </div>
        </motion.div>
      )}
    </AnimatePresence>
  )
}
