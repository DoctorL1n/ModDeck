// Build-time settings from .env that electron-vite passes to the main process (VITE_ prefix).
// The same public values the renderer uses: the Supabase URL and the publishable key.
interface ImportMetaEnv {
  readonly VITE_SUPABASE_URL?: string
  readonly VITE_SUPABASE_PUBLISHABLE_KEY?: string
  readonly VITE_SUPABASE_ANON_KEY?: string
}

interface ImportMeta {
  readonly env: ImportMetaEnv
}
