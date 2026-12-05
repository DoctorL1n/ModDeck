import { useEffect, useState } from 'react'
import { AnimatePresence, MotionConfig, motion } from 'motion/react'
import { SettingsProvider, useSettings } from './state/settings'
import { ToastProvider } from './state/toast'
import { OnlineProvider, useOnline } from './state/online'
import { RequestsProvider } from './state/requests'
import { LibraryProvider, useLibrary } from './state/library'
import { LoaderProvider } from './state/loader'
import { RemoteProvider } from './state/remote'
import { NavProvider, useNav } from './state/nav'
import { Splash } from './components/Splash'
import { WhatsNew } from './components/WhatsNew'
import { Welcome } from './components/Welcome'
import { updateBusy, useUpdateState } from './state/update'
import { useToast } from './state/toast'
import { TitleBar } from './components/TitleBar'
import { Sidebar } from './components/Sidebar'
import { Home } from './components/Home'
import { GamePage } from './components/GamePage'
import { OwnerPanel } from './components/OwnerPanel'
import { RequestsPage } from './components/RequestsPage'

const MIN_SPLASH_MS = 1800

function Shell({ updateError }: { updateError?: string }): React.JSX.Element {
  const { view } = useNav()
  const toast = useToast()
  useEffect(() => {
    if (updateError) toast({ tone: 'error', title: "ModDeck couldn't update", body: `${updateError} Use the update button at the top to try again.` })
  }, [updateError, toast])
  const key = view.name === 'game' ? `game:${view.id}` : view.name
  return (
    <motion.div className="shell" initial={{ opacity: 0 }} animate={{ opacity: 1 }} transition={{ duration: 0.5 }}>
      <TitleBar />
      <div className="body">
        <Sidebar />
        <main className="main">
          <AnimatePresence mode="wait">
            <motion.div
              key={key}
              className="main-scroll"
              initial={{ opacity: 0, y: 14 }}
              animate={{ opacity: 1, y: 0 }}
              exit={{ opacity: 0, y: -10 }}
              transition={{ duration: 0.28, ease: [0.22, 1, 0.36, 1] }}
            >
              {view.name === 'home' && <Home />}
              {view.name === 'game' && <GamePage id={view.id} />}
              {view.name === 'requests' && <RequestsPage />}
              {view.name === 'owner' && <OwnerPanel />}
            </motion.div>
          </AnimatePresence>
        </main>
      </div>
      <WhatsNew />
    </motion.div>
  )
}

function Root(): React.JSX.Element {
  const lib = useLibrary()
  const online = useOnline()
  const update = useUpdateState()
  // The splash waits for the launch-time update only; later updates go through the top bar.
  const [launchUpdateDone, setLaunchUpdateDone] = useState(false)
  useEffect(() => {
    if (!updateBusy(update)) setLaunchUpdateDone(true)
  }, [update])
  const { settings } = useSettings()
  const [minElapsed, setMinElapsed] = useState(false)
  useEffect(() => {
    const t = setTimeout(() => setMinElapsed(true), settings.startupIntro ? MIN_SPLASH_MS : 0)
    return () => clearTimeout(t)
    // Only at startup.
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [])
  const showSplash =
    !lib.firstLoadDone || !minElapsed || (!lib.scan && !!lib.error) || (!launchUpdateDone && updateBusy(update)) || !online.sessionChecked
  // Ask "Discord or guest?" until the player signs in or picks guest. Skipped when online features aren't set up.
  const showWelcome = online.configured && !online.session && !online.guest
  // A failed download is worth telling the user about; a failed check (e.g. offline) isn't.
  const updateError = update.phase === 'error' && update.version ? update.message : undefined

  return (
    <AnimatePresence mode="wait">
      {showSplash ? (
        <Splash
          key="splash"
          progress={lib.progress}
          error={lib.firstLoadDone ? lib.error : null}
          onRetry={() => void lib.rescan()}
          update={update}
          onSkipUpdate={() => void window.moddeck.update.skip()}
        />
      ) : showWelcome ? (
        <Welcome key="welcome" />
      ) : (
        <Shell key="shell" updateError={updateError} />
      )}
    </AnimatePresence>
  )
}

// "Animations" off in Settings: motion skips movement (fades stay), and styles.css stops CSS transitions.
function Motion({ children }: { children: React.ReactNode }): React.JSX.Element {
  const { settings } = useSettings()
  return <MotionConfig reducedMotion={settings.animations ? 'user' : 'always'}>{children}</MotionConfig>
}

export default function App(): React.JSX.Element {
  return (
    <SettingsProvider>
      <Motion>
        <ToastProvider>
          <RemoteProvider>
            <OnlineProvider>
              <RequestsProvider>
                <LibraryProvider>
                  <LoaderProvider>
                    <NavProvider>
                      <Root />
                    </NavProvider>
                  </LoaderProvider>
                </LibraryProvider>
              </RequestsProvider>
            </OnlineProvider>
          </RemoteProvider>
        </ToastProvider>
      </Motion>
    </SettingsProvider>
  )
}
