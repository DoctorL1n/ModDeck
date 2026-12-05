// Player settings: the color theme and a few on/off switches. Stored on this PC only (localStorage),
// so they work for guests too. The theme colors themselves are in styles.css ([data-theme='…']).
import { createContext, useCallback, useContext, useMemo, useState, type ReactNode } from 'react'

export type ThemeId = 'moddeck' | 'midnight' | 'ocean' | 'rose' | 'aurora' | 'sunset'

export interface Settings {
  theme: ThemeId
  /** Page transitions, hover effects and other motion. Off: everything changes instantly. */
  animations: boolean
  /** Keep the logo screen up for a moment at startup, even when loading is quick. */
  startupIntro: boolean
  /** A notice in the corner when new news arrives (the bell's badge shows either way). */
  newsPopups: boolean
  /** The "What's new" window once after each ModDeck update. */
  whatsNew: boolean
}

export const THEMES: { id: ThemeId; name: string; description: string }[] = [
  { id: 'moddeck', name: 'ModDeck', description: 'Dark blue with purple' },
  { id: 'midnight', name: 'Midnight', description: 'Pure black, for OLED screens' },
  { id: 'ocean', name: 'Ocean', description: 'Deep blue with sky blue' },
  { id: 'rose', name: 'Rose', description: 'Dark plum with pink' },
  { id: 'aurora', name: 'Aurora', description: 'Dark green with teal' },
  { id: 'sunset', name: 'Sunset', description: 'Dark brown with orange' }
]

export const DEFAULT_SETTINGS: Settings = { theme: 'moddeck', animations: true, startupIntro: true, newsPopups: true, whatsNew: true }

const KEY = 'moddeck.settings'

/** The saved settings, with anything missing or invalid replaced by the default. */
export function readSettings(): Settings {
  let saved: Record<string, unknown> = {}
  try {
    const v: unknown = JSON.parse(localStorage.getItem(KEY) ?? '{}')
    if (v && typeof v === 'object' && !Array.isArray(v)) saved = v as Record<string, unknown>
  } catch {
    // Unreadable: use the defaults.
  }
  const bool = (k: keyof Settings): boolean => (typeof saved[k] === 'boolean' ? (saved[k] as boolean) : (DEFAULT_SETTINGS[k] as boolean))
  return {
    theme: THEMES.some((t) => t.id === saved.theme) ? (saved.theme as ThemeId) : DEFAULT_SETTINGS.theme,
    animations: bool('animations'),
    startupIntro: bool('startupIntro'),
    newsPopups: bool('newsPopups'),
    whatsNew: bool('whatsNew')
  }
}

/** Puts the theme and the animation switch on <html>, where styles.css picks them up. */
export function applySettings(s: Settings): void {
  const root = document.documentElement
  root.dataset.theme = s.theme
  root.dataset.motion = s.animations ? 'on' : 'off'
}

interface SettingsCtx {
  settings: Settings
  update(patch: Partial<Settings>): void
  reset(): void
}

const Ctx = createContext<SettingsCtx | null>(null)
export const useSettings = (): SettingsCtx => useContext(Ctx)!

export function SettingsProvider({ children }: { children: ReactNode }): React.JSX.Element {
  const [settings, setSettings] = useState<Settings>(readSettings)

  const save = useCallback((next: Settings) => {
    localStorage.setItem(KEY, JSON.stringify(next))
    applySettings(next)
    setSettings(next)
  }, [])
  const update = useCallback((patch: Partial<Settings>) => save({ ...readSettings(), ...patch }), [save])
  const reset = useCallback(() => save(DEFAULT_SETTINGS), [save])

  const value = useMemo(() => ({ settings, update, reset }), [settings, update, reset])
  return <Ctx.Provider value={value}>{children}</Ctx.Provider>
}
