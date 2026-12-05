import { useState } from 'react'
import { motion } from 'motion/react'
import { Bug } from 'lucide-react'
import { Logo } from './Brand'
import { ProfileMenu } from './ProfileMenu'
import { AppBugDialog } from './AppBugDialog'
import { UpdateButton } from './UpdateButton'
import { NewsButton } from './NewsPanel'
import { SettingsButton } from './SettingsDialog'
import { useNav } from '../state/nav'
import { useOnline } from '../state/online'

export function TitleBar(): React.JSX.Element {
  const { view, goHome, openRequests, openOwner } = useNav()
  const { isOwner, openReportCount, openAppReportCount } = useOnline()
  const [bugOpen, setBugOpen] = useState(false)

  const tabs = [
    { key: 'library', label: 'Library', active: view.name === 'home' || view.name === 'game', onClick: goHome, show: true },
    { key: 'requests', label: 'Requests', active: view.name === 'requests', onClick: openRequests, show: true },
    { key: 'owner', label: 'Owner Panel', active: view.name === 'owner', onClick: openOwner, show: isOwner, count: openReportCount + openAppReportCount }
  ]

  return (
    <header className="titlebar">
      <div className="brand">
        <Logo size={30} />
        <span>
          Mod<b>Deck</b>
        </span>
      </div>
      <nav className="topnav">
        {tabs
          .filter((t) => t.show)
          .map((t) => (
            <button key={t.key} className={`topnav-tab ${t.active ? 'active' : ''}`} onClick={t.onClick}>
              {t.label}
              {!!t.count && <span className="count-pill">{t.count}</span>}
              {t.active && <motion.span layoutId="topnav-underline" className="topnav-underline" transition={{ type: 'spring', stiffness: 500, damping: 38 }} />}
            </button>
          ))}
      </nav>
      <div className="titlebar-spacer" />
      <div className="titlebar-icons">
        <UpdateButton />
        <NewsButton />
        <SettingsButton />
        <button className="titlebar-icon" title="Report a ModDeck bug" onClick={() => setBugOpen(true)}>
          <Bug size={17} />
        </button>
      </div>
      <ProfileMenu />
      <AppBugDialog open={bugOpen} onClose={() => setBugOpen(false)} />
    </header>
  )
}
