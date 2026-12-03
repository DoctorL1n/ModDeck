import { createContext, useCallback, useContext, useMemo, useState, type ReactNode } from 'react'

export type View = { name: 'home' } | { name: 'game'; id: string } | { name: 'requests' } | { name: 'owner' }
export type SideTab = 'supported' | 'unsupported'

interface NavState {
  view: View
  openGame(id: string): void
  goHome(): void
  openRequests(): void
  openOwner(): void
  sideTab: SideTab
  setSideTab(t: SideTab): void
  query: string
  setQuery(q: string): void
}

const NavCtx = createContext<NavState | null>(null)
export const useNav = (): NavState => useContext(NavCtx)!

export function NavProvider({ children }: { children: ReactNode }): React.JSX.Element {
  const [view, setView] = useState<View>({ name: 'home' })
  const [sideTab, setSideTab] = useState<SideTab>('supported')
  const [query, setQuery] = useState('')
  const openGame = useCallback((id: string) => setView({ name: 'game', id }), [])
  const goHome = useCallback(() => setView({ name: 'home' }), [])
  const openRequests = useCallback(() => setView({ name: 'requests' }), [])
  const openOwner = useCallback(() => setView({ name: 'owner' }), [])
  const value = useMemo(
    () => ({ view, openGame, goHome, openRequests, openOwner, sideTab, setSideTab, query, setQuery }),
    [view, openGame, goHome, openRequests, openOwner, sideTab, query]
  )
  return <NavCtx.Provider value={value}>{children}</NavCtx.Provider>
}
