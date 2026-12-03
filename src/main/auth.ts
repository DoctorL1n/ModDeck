import { createServer, type Server } from 'node:http'
import type { BrowserWindow } from 'electron'
import { AUTH_PATH, AUTH_PORT, AUTH_REDIRECT_URL, IPC } from '@shared/constants'

// Discord login: Supabase redirects the browser to http://127.0.0.1:47321/auth/callback?code=...
// This tiny local server catches that code and hands it to the renderer, which finishes the PKCE exchange.

let server: Server | null = null
let idleTimer: NodeJS.Timeout | null = null

const escapeHtml = (s: string): string =>
  s.replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' })[c] as string)

function page(ok: boolean, error?: string): string {
  const title = ok ? 'You are logged in' : 'Login failed'
  const body = ok ? 'You can close this tab and go back to ModDeck.' : escapeHtml(error ?? 'Unknown error')
  const color = ok ? '#5ac24a' : '#ef5350'
  return `<!doctype html><html><head><meta charset="utf-8"><title>ModDeck - ${title}</title>
<style>body{margin:0;height:100vh;display:grid;place-items:center;background:radial-gradient(circle at 50% 30%,#1d2433,#0c0f15);
font-family:'Segoe UI',system-ui,sans-serif;color:#e8ecf2}.card{text-align:center;padding:48px 56px;border-radius:18px;
background:rgba(255,255,255,.04);border:1px solid rgba(255,255,255,.08);box-shadow:0 30px 80px rgba(0,0,0,.5)}
.dot{width:56px;height:56px;border-radius:50%;margin:0 auto 18px;background:${color};box-shadow:0 0 40px ${color}88}
h1{margin:0 0 8px;font-size:22px}p{margin:0;color:#9aa4b4}</style></head>
<body><div class="card"><div class="dot"></div><h1>${title}</h1><p>${body}</p></div>
<script>setTimeout(function(){window.close()},2500)</script></body></html>`
}

function stop(): void {
  if (idleTimer) clearTimeout(idleTimer)
  idleTimer = null
  const s = server
  server = null
  setTimeout(() => s?.close(), 500)
}

function armIdleTimer(): void {
  if (idleTimer) clearTimeout(idleTimer)
  idleTimer = setTimeout(stop, 5 * 60 * 1000)
}

/** Starts the callback listener (if needed) and returns the redirect URL to give Supabase. */
export function beginAuth(win: BrowserWindow): Promise<string> {
  return new Promise((resolve, reject) => {
    if (server?.listening) {
      armIdleTimer()
      resolve(AUTH_REDIRECT_URL)
      return
    }
    const s = createServer((req, res) => {
      const url = new URL(req.url ?? '/', `http://127.0.0.1:${AUTH_PORT}`)
      if (url.pathname !== AUTH_PATH) {
        res.writeHead(404).end()
        return
      }
      const code = url.searchParams.get('code') ?? undefined
      const error = url.searchParams.get('error_description') ?? url.searchParams.get('error') ?? undefined
      res.writeHead(200, { 'Content-Type': 'text/html; charset=utf-8' }).end(page(!!code && !error, error))
      if (!win.isDestroyed()) {
        win.webContents.send(IPC.authCallback, { code, error })
        if (win.isMinimized()) win.restore()
        win.focus()
      }
      stop()
    })
    s.on('error', (err: NodeJS.ErrnoException) => {
      server = null
      reject(new Error(err.code === 'EADDRINUSE' ? `Port ${AUTH_PORT} is already in use by another program.` : err.message))
    })
    s.listen(AUTH_PORT, '127.0.0.1', () => {
      server = s
      armIdleTimer()
      resolve(AUTH_REDIRECT_URL)
    })
  })
}
