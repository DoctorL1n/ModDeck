import { createContext, useCallback, useContext, useEffect, useMemo, useState, type ReactNode } from 'react'
import type { Session } from '@supabase/supabase-js'
import type { AppReport, AppReportCategory, OnlineMod, Profile, Report, ReportCategory } from '@shared/types'
import { onlineConfigured, supabase } from '../lib/supabase'
import { useToast } from './toast'

export type AuthorProfile = Pick<Profile, 'id' | 'username' | 'display_name' | 'avatar_url'>

export interface NewReport {
  mod_id: string
  category: ReportCategory
  feature: string | null
  message: string
  game_build: string | null
  mod_version: string | null
  loader_version: string | null
}

export interface NewAppReport {
  category: AppReportCategory
  message: string
  app_version: string | null
  os_version: string | null
  screen: string | null
}

interface OnlineState {
  configured: boolean
  session: Session | null
  /** False until the saved login (if any) has been read, so the welcome screen doesn't flash. */
  sessionChecked: boolean
  /** The player chose "Continue as guest" on the welcome screen. Remembered until they log out. */
  guest: boolean
  continueAsGuest(): void
  profile: Profile | null
  isOwner: boolean
  /** The owner's public profile, shown as the mod author. */
  author: AuthorProfile | null
  mods: Record<string, OnlineMod>
  /** True once the mod statuses were read from the server. A mod with no row then has no status published yet. */
  modsLoaded: boolean
  loginPending: boolean
  login(): Promise<void>
  /** Stops waiting for the browser login (the player closed it or changed their mind). */
  cancelLogin(): void
  logout(): Promise<void>
  submitReport(r: NewReport): Promise<void>
  myReports(): Promise<Report[]>
  // owner only (enforced by row-level security on the server)
  listReports(): Promise<Report[]>
  updateReport(id: number, patch: Partial<Pick<Report, 'status' | 'owner_note'>>): Promise<void>
  saveMod(row: Partial<OnlineMod> & { id: string; name: string }): Promise<void>
  openReportCount: number
  /** Bumps whenever a report is created or changed (realtime), so lists can refresh. */
  reportsVersion: number
  // Bug reports about ModDeck itself
  submitAppReport(r: NewAppReport): Promise<void>
  myAppReports(): Promise<AppReport[]>
  listAppReports(): Promise<AppReport[]>
  updateAppReport(id: number, patch: Partial<Pick<AppReport, 'status' | 'owner_note'>>): Promise<void>
  openAppReportCount: number
  appReportsVersion: number
}

const OnlineCtx = createContext<OnlineState | null>(null)
export const useOnline = (): OnlineState => useContext(OnlineCtx)!

const GUEST_KEY = 'moddeck.guest'

const fail = (error: { message: string } | null): void => {
  if (error) throw new Error(error.message)
}

export function OnlineProvider({ children }: { children: ReactNode }): React.JSX.Element {
  const toast = useToast()
  const [session, setSession] = useState<Session | null>(null)
  const [sessionChecked, setSessionChecked] = useState(!supabase)
  const [guest, setGuest] = useState(() => localStorage.getItem(GUEST_KEY) === '1')
  const [profile, setProfile] = useState<Profile | null>(null)
  const [author, setAuthor] = useState<AuthorProfile | null>(null)
  const [mods, setMods] = useState<Record<string, OnlineMod>>({})
  const [modsLoaded, setModsLoaded] = useState(false)
  const [loginPending, setLoginPending] = useState(false)
  const [openReportCount, setOpenReportCount] = useState(0)
  const [reportsVersion, setReportsVersion] = useState(0)
  const [openAppReportCount, setOpenAppReportCount] = useState(0)
  const [appReportsVersion, setAppReportsVersion] = useState(0)
  const userId = session?.user.id
  const isOwner = profile?.role === 'owner'

  // Session
  useEffect(() => {
    if (!supabase) return
    void supabase.auth
      .getSession()
      .then(({ data }) => setSession(data.session))
      .finally(() => setSessionChecked(true))
    const { data } = supabase.auth.onAuthStateChange((_event, s) => setSession(s))
    return () => data.subscription.unsubscribe()
  }, [])

  // Discord login finishes here: main process forwards ?code= from the browser redirect.
  useEffect(() => {
    if (!supabase) return
    return window.moddeck.auth.onCallback(async ({ code, error }) => {
      setLoginPending(false)
      if (error || !code) {
        toast({ tone: 'error', title: 'Login failed', body: error ?? 'No login code was received.' })
        return
      }
      const { error: exchangeError } = await supabase!.auth.exchangeCodeForSession(code)
      if (exchangeError) toast({ tone: 'error', title: 'Login failed', body: exchangeError.message })
      else toast({ tone: 'success', title: 'Logged in', body: 'Welcome to ModDeck!' })
    })
  }, [toast])

  // Own profile
  useEffect(() => {
    if (!supabase || !userId) {
      setProfile(null)
      return
    }
    let alive = true
    void supabase
      .from('profiles')
      .select('*')
      .eq('id', userId)
      .maybeSingle()
      .then(({ data }) => alive && setProfile((data as Profile | null) ?? null))
    return () => {
      alive = false
    }
  }, [userId])

  // Public catalog: mod statuses + owner profile, kept live.
  useEffect(() => {
    if (!supabase) return
    const sb = supabase
    void Promise.all([
      sb.from('mods').select('*'),
      sb.from('profiles').select('id,username,display_name,avatar_url').eq('role', 'owner').order('created_at').limit(1).maybeSingle()
    ]).then(([modsRes, ownerRes]) => {
      if (modsRes.data) {
        setMods(Object.fromEntries((modsRes.data as OnlineMod[]).map((m) => [m.id, m])))
        setModsLoaded(true)
      }
      setAuthor((ownerRes.data as AuthorProfile | null) ?? null)
    })
    const channel = sb
      .channel('mods-live')
      .on('postgres_changes', { event: '*', schema: 'public', table: 'mods' }, (payload) => {
        if (payload.eventType === 'DELETE') {
          const id = (payload.old as Partial<OnlineMod>).id
          if (id) setMods((m) => Object.fromEntries(Object.entries(m).filter(([k]) => k !== id)))
        } else {
          const row = payload.new as OnlineMod
          setMods((m) => ({ ...m, [row.id]: row }))
        }
      })
      .subscribe()
    return () => {
      void sb.removeChannel(channel)
    }
  }, [userId])

  // Owner: open report count + live updates.
  useEffect(() => {
    if (!supabase || !isOwner) {
      setOpenReportCount(0)
      return
    }
    const sb = supabase
    const refreshCount = (): void => {
      void sb
        .from('reports')
        .select('id', { count: 'exact', head: true })
        .eq('status', 'open')
        .then(({ count }) => setOpenReportCount(count ?? 0))
    }
    refreshCount()
    const channel = sb
      .channel('reports-live')
      .on('postgres_changes', { event: '*', schema: 'public', table: 'reports' }, (payload) => {
        refreshCount()
        setReportsVersion((v) => v + 1)
        if (payload.eventType === 'INSERT') {
          const r = payload.new as Report
          toast({ tone: 'info', title: 'New problem report', body: `${r.mod_id} · build ${r.game_build ?? '?'}: ${r.message.slice(0, 90)}` })
        }
      })
      .subscribe()
    return () => {
      void sb.removeChannel(channel)
    }
  }, [isOwner, toast])

  // Owner: open ModDeck bug reports + live updates.
  useEffect(() => {
    if (!supabase || !isOwner) {
      setOpenAppReportCount(0)
      return
    }
    const sb = supabase
    const refreshCount = (): void => {
      void sb
        .from('app_reports')
        .select('id', { count: 'exact', head: true })
        .eq('status', 'open')
        .then(({ count }) => setOpenAppReportCount(count ?? 0))
    }
    refreshCount()
    const channel = sb
      .channel('app-reports-live')
      .on('postgres_changes', { event: '*', schema: 'public', table: 'app_reports' }, (payload) => {
        refreshCount()
        setAppReportsVersion((v) => v + 1)
        if (payload.eventType === 'INSERT') {
          const r = payload.new as AppReport
          toast({ tone: 'info', title: 'New ModDeck bug report', body: `${r.screen ?? 'ModDeck'}: ${r.message.slice(0, 90)}` })
        }
      })
      .subscribe()
    return () => {
      void sb.removeChannel(channel)
    }
  }, [isOwner, toast])

  const login = useCallback(async () => {
    if (!supabase) throw new Error('Online features are not configured.')
    const redirectTo = await window.moddeck.auth.begin()
    const { data, error } = await supabase.auth.signInWithOAuth({
      provider: 'discord',
      options: { redirectTo, skipBrowserRedirect: true, scopes: 'identify email' }
    })
    if (error || !data.url) throw new Error(error?.message ?? 'Could not start Discord login.')
    setLoginPending(true)
    await window.moddeck.openExternal(data.url)
  }, [])

  const cancelLogin = useCallback(() => setLoginPending(false), [])

  const continueAsGuest = useCallback(() => {
    localStorage.setItem(GUEST_KEY, '1')
    setGuest(true)
    setLoginPending(false)
  }, [])

  const logout = useCallback(async () => {
    await supabase?.auth.signOut()
    // Back to the welcome screen, where the player picks Discord or guest again.
    localStorage.removeItem(GUEST_KEY)
    setGuest(false)
  }, [])

  const submitReport = useCallback(async (r: NewReport) => {
    if (!supabase) throw new Error('Online features are not configured.')
    const { error } = await supabase.from('reports').insert(r)
    fail(error)
  }, [])

  const myReports = useCallback(async (): Promise<Report[]> => {
    if (!supabase || !userId) return []
    const { data, error } = await supabase
      .from('reports')
      .select('*')
      .eq('user_id', userId)
      .order('created_at', { ascending: false })
      .limit(50)
    fail(error)
    return (data as Report[]) ?? []
  }, [userId])

  const listReports = useCallback(async (): Promise<Report[]> => {
    if (!supabase) return []
    const { data, error } = await supabase
      .from('reports')
      .select('*, reporter:profiles(username,display_name,avatar_url)')
      .order('created_at', { ascending: false })
      .limit(300)
    fail(error)
    return (data as Report[]) ?? []
  }, [])

  const updateReport = useCallback(async (id: number, patch: Partial<Pick<Report, 'status' | 'owner_note'>>) => {
    if (!supabase) return
    const { error } = await supabase.from('reports').update(patch).eq('id', id)
    fail(error)
  }, [])

  const saveMod = useCallback(async (row: Partial<OnlineMod> & { id: string; name: string }) => {
    if (!supabase) return
    const { data, error } = await supabase.from('mods').upsert(row).select().single()
    fail(error)
    if (data) setMods((m) => ({ ...m, [(data as OnlineMod).id]: data as OnlineMod }))
  }, [])

  const submitAppReport = useCallback(async (r: NewAppReport) => {
    if (!supabase) throw new Error('Online features are not configured.')
    const { error } = await supabase.from('app_reports').insert(r)
    fail(error)
  }, [])

  const myAppReports = useCallback(async (): Promise<AppReport[]> => {
    if (!supabase || !userId) return []
    const { data, error } = await supabase
      .from('app_reports')
      .select('*')
      .eq('user_id', userId)
      .order('created_at', { ascending: false })
      .limit(50)
    fail(error)
    return (data as AppReport[]) ?? []
  }, [userId])

  const listAppReports = useCallback(async (): Promise<AppReport[]> => {
    if (!supabase) return []
    const { data, error } = await supabase
      .from('app_reports')
      .select('*, reporter:profiles(username,display_name,avatar_url)')
      .order('created_at', { ascending: false })
      .limit(300)
    fail(error)
    return (data as AppReport[]) ?? []
  }, [])

  const updateAppReport = useCallback(async (id: number, patch: Partial<Pick<AppReport, 'status' | 'owner_note'>>) => {
    if (!supabase) return
    const { error } = await supabase.from('app_reports').update(patch).eq('id', id)
    fail(error)
  }, [])

  const value = useMemo<OnlineState>(
    () => ({
      configured: onlineConfigured,
      session,
      sessionChecked,
      guest,
      continueAsGuest,
      profile,
      isOwner,
      author,
      mods,
      modsLoaded,
      loginPending,
      login,
      cancelLogin,
      logout,
      submitReport,
      myReports,
      listReports,
      updateReport,
      saveMod,
      openReportCount,
      reportsVersion,
      submitAppReport,
      myAppReports,
      listAppReports,
      updateAppReport,
      openAppReportCount,
      appReportsVersion
    }),
    [
      session,
      sessionChecked,
      guest,
      continueAsGuest,
      cancelLogin,
      profile,
      isOwner,
      author,
      mods,
      modsLoaded,
      loginPending,
      login,
      logout,
      submitReport,
      myReports,
      listReports,
      updateReport,
      saveMod,
      openReportCount,
      reportsVersion,
      submitAppReport,
      myAppReports,
      listAppReports,
      updateAppReport,
      openAppReportCount,
      appReportsVersion
    ]
  )
  return <OnlineCtx.Provider value={value}>{children}</OnlineCtx.Provider>
}
