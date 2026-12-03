import { createContext, useCallback, useContext, useEffect, useMemo, useState, type ReactNode } from 'react'
import type { ModRequest, ModRequestVote } from '@shared/types'
import { supabase } from '../lib/supabase'
import { useOnline } from './online'

export interface RequestableGame {
  appId: number
  name: string
}

interface RequestsState {
  /** Every requested game, most votes first. Public, kept live. */
  requests: ModRequest[]
  byAppId: Record<number, ModRequest>
  loaded: boolean
  /** The signed-in user's own votes, by app id. */
  myVotes: Record<number, ModRequestVote>
  /** Requests the game if nobody has yet, then adds the user's vote. */
  requestMod(game: RequestableGame, message: string): Promise<'created' | 'voted'>
  unvote(appId: number): Promise<void>
  // owner only (enforced by row-level security on the server)
  listVotes(appId: number): Promise<ModRequestVote[]>
  updateRequest(appId: number, patch: Partial<Pick<ModRequest, 'status' | 'owner_note'>>): Promise<void>
  deleteRequest(appId: number): Promise<void>
}

const RequestsCtx = createContext<RequestsState | null>(null)
export const useRequests = (): RequestsState => useContext(RequestsCtx)!

const fail = (error: { message: string; code?: string } | null): void => {
  if (!error) return
  if (error.code === '23505') throw new Error('You already asked for this game.')
  throw new Error(error.message)
}

const sortRequests = (list: ModRequest[]): ModRequest[] =>
  [...list].sort((a, b) => b.votes - a.votes || b.created_at.localeCompare(a.created_at))

export function RequestsProvider({ children }: { children: ReactNode }): React.JSX.Element {
  const online = useOnline()
  const userId = online.session?.user.id
  const [requests, setRequests] = useState<ModRequest[]>([])
  const [loaded, setLoaded] = useState(false)
  const [myVotes, setMyVotes] = useState<Record<number, ModRequestVote>>({})

  const upsertLocal = useCallback((row: ModRequest) => {
    setRequests((list) => sortRequests([...list.filter((r) => r.app_id !== row.app_id), row]))
  }, [])

  // Public list + live updates (vote counts, status changes, new requests).
  useEffect(() => {
    if (!supabase) return
    const sb = supabase
    void sb
      .from('mod_requests')
      .select('*')
      .order('votes', { ascending: false })
      .limit(500)
      .then(({ data }) => {
        if (data) setRequests(sortRequests(data as ModRequest[]))
        setLoaded(true)
      })
    const channel = sb
      .channel('requests-live')
      .on('postgres_changes', { event: '*', schema: 'public', table: 'mod_requests' }, (payload) => {
        if (payload.eventType === 'DELETE') {
          const id = (payload.old as Partial<ModRequest>).app_id
          if (id) setRequests((list) => list.filter((r) => r.app_id !== id))
        } else {
          upsertLocal(payload.new as ModRequest)
        }
      })
      .subscribe()
    return () => {
      void sb.removeChannel(channel)
    }
  }, [upsertLocal])

  // The user's own votes. Filter by user id: the owner can read everyone's votes.
  useEffect(() => {
    if (!supabase || !userId) {
      setMyVotes({})
      return
    }
    let alive = true
    void supabase
      .from('mod_request_votes')
      .select('*')
      .eq('user_id', userId)
      .then(({ data }) => {
        if (alive && data) setMyVotes(Object.fromEntries((data as ModRequestVote[]).map((v) => [v.app_id, v])))
      })
    return () => {
      alive = false
    }
  }, [userId])

  const refreshOne = useCallback(
    async (appId: number) => {
      if (!supabase) return
      const { data } = await supabase.from('mod_requests').select('*').eq('app_id', appId).maybeSingle()
      if (data) upsertLocal(data as ModRequest)
      else setRequests((list) => list.filter((r) => r.app_id !== appId))
    },
    [upsertLocal]
  )

  const byAppId = useMemo(() => Object.fromEntries(requests.map((r) => [r.app_id, r])), [requests])

  const requestMod = useCallback(
    async (game: RequestableGame, message: string): Promise<'created' | 'voted'> => {
      if (!supabase || !userId) throw new Error('Sign in with Discord to request mods.')
      const existed = !!byAppId[game.appId]
      if (!existed) {
        const { error } = await supabase
          .from('mod_requests')
          .upsert({ app_id: game.appId, name: game.name.slice(0, 200) }, { onConflict: 'app_id', ignoreDuplicates: true })
        fail(error)
      }
      const { data, error } = await supabase
        .from('mod_request_votes')
        .insert({ app_id: game.appId, message: message.trim().slice(0, 500) || null })
        .select()
        .single()
      fail(error)
      if (data) setMyVotes((v) => ({ ...v, [game.appId]: data as ModRequestVote }))
      await refreshOne(game.appId)
      return existed ? 'voted' : 'created'
    },
    [userId, byAppId, refreshOne]
  )

  const unvote = useCallback(
    async (appId: number) => {
      if (!supabase || !userId) return
      const { error } = await supabase.from('mod_request_votes').delete().eq('app_id', appId).eq('user_id', userId)
      fail(error)
      setMyVotes((v) => Object.fromEntries(Object.entries(v).filter(([k]) => Number(k) !== appId)))
      await refreshOne(appId)
    },
    [userId, refreshOne]
  )

  const listVotes = useCallback(async (appId: number): Promise<ModRequestVote[]> => {
    if (!supabase) return []
    const { data, error } = await supabase
      .from('mod_request_votes')
      .select('*, voter:profiles(username,display_name,avatar_url)')
      .eq('app_id', appId)
      .order('created_at', { ascending: false })
      .limit(200)
    fail(error)
    return (data as ModRequestVote[]) ?? []
  }, [])

  const updateRequest = useCallback(
    async (appId: number, patch: Partial<Pick<ModRequest, 'status' | 'owner_note'>>) => {
      if (!supabase) return
      const { data, error } = await supabase.from('mod_requests').update(patch).eq('app_id', appId).select().maybeSingle()
      fail(error)
      if (data) upsertLocal(data as ModRequest)
    },
    [upsertLocal]
  )

  const deleteRequest = useCallback(async (appId: number) => {
    if (!supabase) return
    const { error } = await supabase.from('mod_requests').delete().eq('app_id', appId)
    fail(error)
    setRequests((list) => list.filter((r) => r.app_id !== appId))
  }, [])

  const value = useMemo<RequestsState>(
    () => ({ requests, byAppId, loaded, myVotes, requestMod, unvote, listVotes, updateRequest, deleteRequest }),
    [requests, byAppId, loaded, myVotes, requestMod, unvote, listVotes, updateRequest, deleteRequest]
  )
  return <RequestsCtx.Provider value={value}>{children}</RequestsCtx.Provider>
}
