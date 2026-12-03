import { createClient, type SupabaseClient } from '@supabase/supabase-js'

const url = import.meta.env.VITE_SUPABASE_URL
const key = import.meta.env.VITE_SUPABASE_PUBLISHABLE_KEY ?? import.meta.env.VITE_SUPABASE_ANON_KEY

/** False until a real Supabase project is put in `.env` (see docs/ONLINE-SETUP.md). */
export const onlineConfigured = !!url && !!key && !url.includes('YOUR-PROJECT') && !key.includes('xxxx')

export const supabase: SupabaseClient | null = onlineConfigured
  ? createClient(url!, key!, {
      auth: {
        flowType: 'pkce',
        persistSession: true,
        autoRefreshToken: true,
        detectSessionInUrl: false
      }
    })
  : null
