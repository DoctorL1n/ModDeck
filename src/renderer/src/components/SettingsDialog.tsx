import { useEffect, useState } from 'react'
import { Bell, Check, Clapperboard, RotateCcw, Settings as Gear, Sparkles, Wand2 } from 'lucide-react'
import { Modal } from './Modal'
import { DEFAULT_SETTINGS, THEMES, useSettings, type Settings } from '../state/settings'

type Toggle = keyof Omit<Settings, 'theme'>

const OPTIONS: { key: Toggle; icon: React.JSX.Element; label: string; description: string }[] = [
  { key: 'animations', icon: <Wand2 size={16} />, label: 'Animations', description: 'Page transitions, hover effects and motion. Turn off to make everything change instantly.' },
  { key: 'startupIntro', icon: <Clapperboard size={16} />, label: 'Startup intro', description: 'Show the ModDeck logo for a moment when the app opens, even if loading is quick.' },
  { key: 'newsPopups', icon: <Bell size={16} />, label: 'News pop-ups', description: 'A notice in the corner when new news or a mod update arrives. The bell shows a badge either way.' },
  { key: 'whatsNew', icon: <Sparkles size={16} />, label: '"What\'s new" after updates', description: 'Show the list of changes once after ModDeck updates. The sidebar button still opens it.' }
]

function Switch({ on, label, onChange }: { on: boolean; label: string; onChange(on: boolean): void }): React.JSX.Element {
  return (
    <button type="button" role="switch" aria-checked={on} aria-label={label} className={`switch ${on ? 'on' : ''}`} onClick={() => onChange(!on)}>
      <span className="switch-knob" />
    </button>
  )
}

/** Gear in the title bar; opens the Settings window. */
export function SettingsButton(): React.JSX.Element {
  const { settings, update, reset } = useSettings()
  const [open, setOpen] = useState(false)
  const [version, setVersion] = useState('')
  useEffect(() => {
    void window.moddeck.appInfo().then((i) => setVersion(i.version))
  }, [])
  const isDefault = JSON.stringify(settings) === JSON.stringify(DEFAULT_SETTINGS)

  return (
    <>
      <button className="titlebar-icon" title="Settings" onClick={() => setOpen(true)}>
        <Gear size={17} />
      </button>
      <Modal
        open={open}
        onClose={() => setOpen(false)}
        title="Settings"
        icon={<Gear size={18} className="tone-blue" />}
        width={640}
        footer={
          <>
            <span className="grow muted settings-note">Saved on this PC{version ? ` · ModDeck ${version}` : ''}</span>
            <button className="btn sm" disabled={isDefault} onClick={reset}>
              <RotateCcw size={14} /> Reset to defaults
            </button>
            <button className="btn sm primary" onClick={() => setOpen(false)}>
              Done
            </button>
          </>
        }
      >
        <h4 className="settings-heading">Theme</h4>
        <div className="theme-grid" role="radiogroup" aria-label="Theme">
          {THEMES.map((t) => {
            const active = settings.theme === t.id
            return (
              <button
                key={t.id}
                type="button"
                role="radio"
                aria-checked={active}
                data-theme={t.id}
                className={`theme-card ${active ? 'active' : ''}`}
                onClick={() => update({ theme: t.id })}
              >
                {/* A small picture of the app in this theme's own colors. */}
                <span className="theme-preview" aria-hidden>
                  <span className="tp-bar">
                    <span className="tp-dot" />
                    <span className="tp-line" />
                  </span>
                  <span className="tp-body">
                    <span className="tp-side" />
                    <span className="tp-main">
                      <span className="tp-card" />
                      <span className="tp-card" />
                      <span className="tp-btn" />
                    </span>
                  </span>
                </span>
                <span className="theme-name">
                  {t.name}
                  {active && <Check size={14} />}
                </span>
                <span className="theme-desc">{t.description}</span>
              </button>
            )
          })}
        </div>

        <h4 className="settings-heading">Options</h4>
        <div className="settings-options">
          {OPTIONS.map((o) => (
            <div key={o.key} className="settings-row" onClick={() => update({ [o.key]: !settings[o.key] })}>
              <span className="settings-icon">{o.icon}</span>
              <span className="settings-text">
                <b>{o.label}</b>
                <span>{o.description}</span>
              </span>
              <span onClick={(e) => e.stopPropagation()}>
                <Switch on={settings[o.key]} label={o.label} onChange={(on) => update({ [o.key]: on })} />
              </span>
            </div>
          ))}
        </div>
      </Modal>
    </>
  )
}
