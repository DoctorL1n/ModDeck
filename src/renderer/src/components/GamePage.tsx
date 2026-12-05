import { useState } from 'react'
import { AnimatePresence, motion } from 'motion/react'
import {
  AlertTriangle,
  Check,
  CheckCircle2,
  ChevronLeft,
  Copy,
  Cpu,
  Download,
  ExternalLink,
  Flag,
  Flame,
  FolderOpen,
  Gamepad2,
  Heart,
  Info,
  Keyboard,
  Lock,
  Monitor,
  Music,
  ShieldAlert,
  Shield,
  SlidersHorizontal,
  Sparkles,
  Star,
  type LucideIcon
} from 'lucide-react'
import type { Game, GameDetails, GameGraphics, GameSource, GraphicsApi, ModManifest, ProcessStatus } from '@shared/types'
import { Art, Avatar, DiscordIcon, Logo } from './Brand'
import { LoadButton } from './LoadButton'
import { LoadPanel } from './LoadPanel'
import { ReportDialog } from './ReportDialog'
import { RequestDialog } from './RequestDialog'
import { useRequests } from '../state/requests'
import { REQUEST_STATUS } from '../lib/steam'
import { useLibrary } from '../state/library'
import { useNav } from '../state/nav'
import { useOnline } from '../state/online'
import { useLoader } from '../state/loader'
import { loadBlock, modHealth, OWNER_ONLY_STATUSES, STATUS_META, type Health } from '../lib/health'
import { formatBytes, formatUnixDate, SOURCE_LABEL } from '../lib/format'

const TAB_ICONS: Record<string, LucideIcon> = {
  shield: Shield,
  music: Music,
  heart: Heart,
  gamepad: Gamepad2,
  sliders: SlidersHorizontal,
  star: Star
}

function Stat({ k, children }: { k: string; children: React.ReactNode }): React.JSX.Element {
  return (
    <div className="stat">
      <span className="stat-k">{k}</span>
      <span className="stat-v">{children}</span>
    </div>
  )
}

function FeaturesCard({ mod }: { mod: ModManifest }): React.JSX.Element {
  const [tab, setTab] = useState(0)
  const current = mod.tabs[tab]
  const Icon = TAB_ICONS[current?.icon ?? ''] ?? Sparkles
  return (
    <div className="card">
      <h3 className="card-title">
        <Sparkles size={14} /> Features
      </h3>
      <p className="desc">{mod.description}</p>
      <div className="ftabs">
        {mod.tabs.map((t, i) => {
          const TIcon = TAB_ICONS[t.icon ?? ''] ?? Sparkles
          return (
            <button key={t.tab} className={`ftab ${i === tab ? 'active' : ''}`} onClick={() => setTab(i)}>
              <TIcon size={15} /> {t.tab} <em>{t.features.length}</em>
              {i === tab && <motion.span layoutId="ftab-underline" className="ftab-underline" transition={{ type: 'spring', stiffness: 500, damping: 38 }} />}
            </button>
          )
        })}
      </div>
      <AnimatePresence mode="wait">
        <motion.div key={tab} className="fgrid" initial={{ opacity: 0, x: 12 }} animate={{ opacity: 1, x: 0 }} exit={{ opacity: 0, x: -12 }} transition={{ duration: 0.2 }}>
          {current?.features.map((f, i) => (
            <motion.div key={f.name} className="feature" initial={{ opacity: 0, y: 10 }} animate={{ opacity: 1, y: 0, transition: { delay: i * 0.04 } }}>
              <span className="feature-icon">
                <Icon size={16} />
              </span>
              <div>
                <div className="feature-name">
                  {f.name}
                  {f.status && f.status !== 'ready' && <span className={`fstatus ${f.status}`}>{f.status}</span>}
                </div>
                <div className="feature-desc">{f.description}</div>
              </div>
            </motion.div>
          ))}
        </motion.div>
      </AnimatePresence>
    </div>
  )
}

function AboutCard({ game, details }: { game: Game; details?: GameDetails }): React.JSX.Element {
  const storeUrl = details?.storeUrl ?? (game.appId ? `https://store.steampowered.com/app/${game.appId}/` : undefined)
  return (
    <div className="card">
      <h3 className="card-title">
        <Info size={14} /> About the game
      </h3>
      {details?.description && <p className="desc" style={{ fontSize: 13 }}>{details.description}</p>}
      <dl className="kv">
        <dt>Developer</dt>
        <dd>{details?.developers.join(', ') || '—'}</dd>
        <dt>Publisher</dt>
        <dd>{details?.publishers.join(', ') || '—'}</dd>
        {details?.releaseDate && (
          <>
            <dt>Released</dt>
            <dd>{details.releaseDate}</dd>
          </>
        )}
        <dt>Engine</dt>
        <dd>{game.engine ?? 'Unknown'}</dd>
        {game.notInstalled ? (
          <>
            <dt>On this PC</dt>
            <dd>Not installed</dd>
          </>
        ) : (
          <>
            <dt>Installed via</dt>
            <dd>{SOURCE_LABEL[game.source]}</dd>
            <dt>Location</dt>
            <dd className="mono">{game.installDir}</dd>
            <dt>Size</dt>
            <dd>{formatBytes(game.sizeOnDisk)}</dd>
          </>
        )}
        {game.lastUpdated && (
          <>
            <dt>Last update</dt>
            <dd>{formatUnixDate(game.lastUpdated)}</dd>
          </>
        )}
        {storeUrl && (
          <>
            <dt>Game page</dt>
            <dd>
              <span className="link" onClick={() => void window.moddeck.openExternal(storeUrl)}>
                {game.source === 'steam' ? 'Steam store' : 'Store page'} <ExternalLink size={12} />
              </span>
            </dd>
          </>
        )}
      </dl>
    </div>
  )
}

/** The newer of two "1.2.3" versions. */
function newerVersion(a: string, b?: string | null): string {
  if (!b) return a
  const pa = a.split('.').map((n) => Number.parseInt(n, 10) || 0)
  const pb = b.split('.').map((n) => Number.parseInt(n, 10) || 0)
  for (let i = 0; i < Math.max(pa.length, pb.length); i++) {
    if ((pa[i] ?? 0) !== (pb[i] ?? 0)) return (pa[i] ?? 0) > (pb[i] ?? 0) ? a : b
  }
  return a
}

function AuthorCard({ mod }: { mod: ModManifest }): React.JSX.Element {
  const { author, mods } = useOnline()
  const name = author?.display_name ?? author?.username ?? 'ModDeck'
  return (
    <div className="card">
      <h3 className="card-title">Mod by</h3>
      <div className="author">
        {author ? <Avatar url={author.avatar_url} name={name} owner /> : <Logo size={46} />}
        <div>
          <div className="author-name">{name}</div>
          <div className="author-role">
            {author ? <DiscordIcon size={13} /> : null}
            {author?.username ? `@${author.username} · ` : ''}Mod author
          </div>
        </div>
      </div>
      <div style={{ marginTop: 16 }}>
        <div className="vrow">
          <span className="k">Mod version</span>
          {/* The bundled mod can be newer than the version last set in the Owner Panel. */}
          <span className="v">v{newerVersion(mod.version, mods[mod.id]?.mod_version)}</span>
        </div>
        {mod.download && (
          <div className="vrow">
            <span className="k">Download</span>
            <span className="v" title="Downloaded from GitHub and checked against its signature when you load the mod">
              <Download size={14} /> {formatBytes(mod.download.size)} on first load
            </span>
          </div>
        )}
        {mod.hotkey && (
          <div className="vrow">
            <span className="k">Menu key</span>
            <span className="v">
              <Keyboard size={14} /> {mod.hotkey}
            </span>
          </div>
        )}
        {mod.engine && (
          <div className="vrow">
            <span className="k">Built for</span>
            <span className="v">
              <Cpu size={14} /> {mod.engine}
            </span>
          </div>
        )}
      </div>
    </div>
  )
}

function VersionCard({ game, health }: { game: Game; health: Health }): React.JSX.Element {
  return (
    <div className="card">
      <h3 className="card-title">Game version</h3>
      <div className="vrow">
        <span className="k">Mod updated for</span>
        <span className="v mono">build {health.supportedBuild ?? '—'}</span>
      </div>
      <div className="vrow">
        <span className="k">Your game</span>
        {game.notInstalled ? (
          <span className="v">Not installed</span>
        ) : (
          <span className="v mono">
            build {game.buildId ?? '—'}
            {health.buildMatches === true && <CheckCircle2 size={14} className="tone-green" />}
            {health.buildMatches === false && <AlertTriangle size={14} className="tone-amber" />}
          </span>
        )}
      </div>
    </div>
  )
}

const API_LABEL: Record<GraphicsApi, string> = {
  d3d11: 'DirectX 11',
  d3d12: 'DirectX 12',
  vulkan: 'Vulkan',
  opengl: 'OpenGL'
}

/** "DirectX 11 / 12" for the hero tag, from the APIs the mod's menu supports. */
function dxLabel(g: GameGraphics): string {
  const dx = g.apis.filter((a) => a.startsWith('d3d')).map((a) => a.slice(3))
  return dx.length ? `DirectX ${dx.join(' / ')}` : g.apis.map((a) => API_LABEL[a]).join(' / ')
}

const LAUNCH_HINT: Record<GameSource, string> = {
  steam: 'Steam: right-click the game › Properties › General › Launch options.',
  epic: 'Epic Games: Settings › the game › Additional command line arguments.',
  gog: "GOG Galaxy: add it as a launch argument in the game's settings.",
  local: "Add it after the .exe path in a shortcut to the game."
}

/** True when the running game draws with an API the mod's menu can't hook (e.g. Vulkan). */
function wrongRenderer(proc?: ProcessStatus): boolean {
  return !!proc?.modLoaded && (proc.renderer === 'vulkan' || proc.renderer === 'opengl')
}

function GraphicsCard({ graphics, proc, source }: { graphics: GameGraphics; proc?: ProcessStatus; source: GameSource }): React.JSX.Element {
  const [copied, setCopied] = useState(false)
  const r = proc?.running && proc.modLoaded ? proc.renderer : undefined
  const ok = r === 'd3d11' || r === 'd3d12'
  const bad = r === 'vulkan' || r === 'opengl'
  const opt = graphics.launchOption
  const forces = opt?.includes('12') ? 'DirectX 12' : 'DirectX 11'
  const copy = async (): Promise<void> => {
    if (!opt) return
    try {
      await navigator.clipboard.writeText(opt)
      setCopied(true)
      setTimeout(() => setCopied(false), 1600)
    } catch {
      /* clipboard blocked: the option is still shown to copy by hand */
    }
  }
  return (
    <div className="card">
      <h3 className="card-title">Graphics</h3>
      <div className="vrow">
        <span className="k">Menu works with</span>
        <span className="v">
          <Monitor size={14} /> {graphics.apis.map((a) => API_LABEL[a]).join(' or ')}
        </span>
      </div>
      {r && (
        <div className="vrow">
          <span className="k">Game is using</span>
          <span className={`v ${bad ? 'tone-red' : ''}`}>
            {r === 'starting' ? 'Checking…' : r === 'unknown' ? 'Unknown' : API_LABEL[r]}
            {ok && <CheckCircle2 size={14} className="tone-green" />}
            {bad && <AlertTriangle size={14} />}
          </span>
        </div>
      )}
      <p className="gfx-note">
        Run the game with {graphics.apis.filter((a) => a.startsWith('d3d')).map((a) => API_LABEL[a]).join(' or ')}. Some builds can also run on
        Vulkan; the mod still loads there, but the in-game menu can't appear.
        {graphics.note ? ` ${graphics.note}` : ''}
      </p>
      {opt && (
        <div className="gfx-launch">
          <div className="gfx-launch-k">Launch option that forces {forces}</div>
          <div className="gfx-launch-row">
            <code className="mono">{opt}</code>
            <button className="btn sm" onClick={() => void copy()}>
              {copied ? <Check size={14} /> : <Copy size={14} />} {copied ? 'Copied' : 'Copy'}
            </button>
          </div>
          <div className="gfx-hint">{LAUNCH_HINT[source]}</div>
        </div>
      )}
    </div>
  )
}

export function GamePage({ id }: { id: string }): React.JSX.Element {
  const lib = useLibrary()
  const nav = useNav()
  const online = useOnline()
  const { statuses } = useLoader()
  const req = useRequests()
  const [reportOpen, setReportOpen] = useState(false)
  const [requestOpen, setRequestOpen] = useState(false)
  const [logoOk, setLogoOk] = useState(true)
  const entry = lib.entryById(id)

  if (!entry) {
    return (
      <div className="empty-page">
        <div style={{ textAlign: 'center' }}>
          <p>This game is no longer on your PC.</p>
          <button className="btn" onClick={nav.goHome}>
            Back to library
          </button>
        </div>
      </div>
    )
  }

  const { game, mod } = entry
  const details = game.appId ? lib.details[game.appId] : undefined
  const onlineMod = mod ? online.mods[mod.id] : undefined
  const health = mod ? modHealth(mod, game, onlineMod, online.modsLoaded) : null
  const proc = mod ? statuses[mod.id] : undefined
  // Testing/Broken mods: only the owner can load them.
  const block = mod ? loadBlock(onlineMod, online.isOwner) : null
  const ownerOnly = !!mod && online.isOwner && !!onlineMod && OWNER_ONLY_STATUSES.includes(onlineMod.status)
  const protectedGame = game.antiCheat.length > 0
  // A game ModDeck has a mod for, but that isn't on this PC.
  const missing = !!game.notInstalled
  // Unsupported Steam games can be requested (never anti-cheat games: ModDeck won't mod those).
  const canRequest = !mod && !!game.appId && !protectedGame
  const request = game.appId ? req.byAppId[game.appId] : undefined
  const voted = game.appId ? !!req.myVotes[game.appId] : false

  return (
    <div className="gp">
      <div className="gp-hero">
        <motion.div className="gp-hero-media" initial={{ scale: 1.14 }} animate={{ scale: 1 }} transition={{ duration: 1.8, ease: [0.22, 1, 0.36, 1] }}>
          <Art src={game.art.hero ?? game.art.header} title="" showTitle={false} className="gp-hero-img" />
        </motion.div>
        <button className="gp-back" onClick={nav.goHome}>
          <ChevronLeft size={16} /> Library
        </button>
        {game.art.logo && logoOk ? (
          <motion.img
            className="gp-logo"
            src={game.art.logo}
            alt={game.name}
            draggable={false}
            onError={() => setLogoOk(false)}
            initial={{ opacity: 0, y: 24 }}
            animate={{ opacity: 1, y: 0 }}
            transition={{ delay: 0.15, duration: 0.6, ease: [0.22, 1, 0.36, 1] }}
          />
        ) : (
          <motion.h1 className="gp-title" initial={{ opacity: 0, y: 24 }} animate={{ opacity: 1, y: 0 }} transition={{ delay: 0.15, duration: 0.6 }}>
            {game.name}
          </motion.h1>
        )}
        <motion.div className="gp-tags" initial={{ opacity: 0 }} animate={{ opacity: 1 }} transition={{ delay: 0.3 }}>
          {game.engine && (
            <span className="tag">
              <Cpu size={13} /> {game.engine}
            </span>
          )}
          <span className="tag">{SOURCE_LABEL[game.source]}</span>
          {mod?.game.graphics && (
            <span className="tag">
              <Monitor size={13} /> {dxLabel(mod.game.graphics)}
            </span>
          )}
          {protectedGame && (
            <span className="tag warn">
              <ShieldAlert size={13} /> {game.antiCheat.join(', ')}
            </span>
          )}
        </motion.div>
      </div>

      <motion.div className="gp-actionbar" initial={{ opacity: 0, y: 20 }} animate={{ opacity: 1, y: 0 }} transition={{ delay: 0.08, duration: 0.45 }}>
        <LoadButton entry={entry} />
        {mod && health ? (
          <>
            <Stat k="Mod status">
              <span className={`dot tone-${health.tone}`} /> {health.label}
            </Stat>
            <Stat k="Updated for">
              <span className="mono">build {health.supportedBuild ?? '—'}</span>
            </Stat>
            <Stat k="Your game">
              {missing ? (
                'Not installed'
              ) : (
                <>
                  <span className="mono">build {game.buildId ?? '—'}</span>
                  {health.buildMatches === true && <CheckCircle2 size={14} className="tone-green" />}
                  {health.buildMatches === false && <AlertTriangle size={14} className="tone-amber" />}
                </>
              )}
            </Stat>
            {proc?.running && (
              <Stat k="Game">
                <span className="dot pulse tone-green" /> Running
              </Stat>
            )}
          </>
        ) : (
          <Stat k="Status">{protectedGame ? 'Anti-cheat protected' : 'No mod for this game yet'}</Stat>
        )}
        <div className="gp-actions">
          {(details?.storeUrl || game.appId) && (
            <button className="btn" onClick={() => void window.moddeck.openExternal(details?.storeUrl ?? `https://store.steampowered.com/app/${game.appId}/`)}>
              <ExternalLink size={15} /> Game page
            </button>
          )}
          {!missing && (
            <button className="btn btn-icon" title="Open game folder" onClick={() => void window.moddeck.openGameFolder(game.id)}>
              <FolderOpen size={16} />
            </button>
          )}
          {mod && !missing && (
            <button className="btn" onClick={() => setReportOpen(true)}>
              <Flag size={15} /> Report a problem
            </button>
          )}
          {canRequest && (
            <button className={`btn ${voted ? '' : 'primary'}`} onClick={() => setRequestOpen(true)}>
              {voted ? <CheckCircle2 size={15} /> : <Sparkles size={15} />} {voted ? 'You requested a mod' : 'Request a mod'}
            </button>
          )}
        </div>
      </motion.div>

      {mod && <LoadPanel modId={mod.id} />}

      <div className="gp-body">
        <motion.div className="stack" initial={{ opacity: 0, y: 16 }} animate={{ opacity: 1, y: 0 }} transition={{ delay: 0.15 }}>
          {mod ? (
            <FeaturesCard mod={mod} />
          ) : (
            <div className="card">
              <h3 className="card-title">Mod</h3>
              {protectedGame ? (
                <div className="callout red">
                  <ShieldAlert size={16} />
                  <span>
                    {game.name} is protected by {game.antiCheat.join(', ')}. ModDeck never loads mods into games with anti-cheat, because
                    that could get your account banned.
                  </span>
                </div>
              ) : (
                <>
                  <div className="callout gray">
                    <Info size={16} />
                    <span>There's no mod for this game yet. When one is added, the game moves to the Supported tab automatically.</span>
                  </div>
                  {canRequest && (
                    <div className="req-inline">
                      <Flame size={18} className="tone-violet" />
                      <span className="grow">
                        {request ? (
                          <>
                            <b>
                              {request.votes} {request.votes === 1 ? 'player has' : 'players have'}
                            </b>{' '}
                            asked for a mod · {REQUEST_STATUS[request.status].label}
                            {request.owner_note && <span className="muted"> · “{request.owner_note}”</span>}
                          </>
                        ) : (
                          <>Nobody has asked for a mod for this game yet. Be the first!</>
                        )}
                      </span>
                      <button className="btn sm" onClick={() => setRequestOpen(true)}>
                        {voted ? 'View request' : request ? 'Add my vote' : 'Request a mod'}
                      </button>
                    </div>
                  )}
                </>
              )}
            </div>
          )}
          {mod?.changelog?.length ? (
            <div className="card">
              <h3 className="card-title">Changelog</h3>
              {mod.changelog.map((c) => (
                <div key={c.version} className="changelog-item">
                  <h4>
                    v{c.version} <span className="muted" style={{ fontWeight: 400, fontSize: 12 }}>{c.date}</span>
                  </h4>
                  <ul>
                    {c.notes.map((n) => (
                      <li key={n}>{n}</li>
                    ))}
                  </ul>
                </div>
              ))}
            </div>
          ) : null}
        </motion.div>

        <motion.div className="stack" initial={{ opacity: 0, y: 16 }} animate={{ opacity: 1, y: 0 }} transition={{ delay: 0.22 }}>
          {missing && (
            <div className="callout blue">
              <Download size={16} />
              <span>
                {game.name} isn't installed on this PC. {game.appId ? 'Get it on Steam' : 'Install it'}, then click Rescan at the bottom of the
                sidebar to load the mod.
              </span>
            </div>
          )}
          {mod && wrongRenderer(proc) && (
            <div className="callout red">
              <AlertTriangle size={16} />
              <span>
                {game.name} is running on {proc?.renderer === 'vulkan' ? 'Vulkan' : 'OpenGL'}, so the {mod.name} menu can't show. Close the game
                {mod.game.graphics?.launchOption ? (
                  <>
                    , add <code className="mono">{mod.game.graphics.launchOption}</code> to its launch options
                  </>
                ) : null}{' '}
                and start it again with DirectX 11 or 12.
              </span>
            </div>
          )}
          {block ? (
            <div className={`callout ${block.status === 'broken' ? 'red' : 'blue'}`}>
              <Lock size={16} />
              <span>{block.detail}</span>
            </div>
          ) : (
            health &&
            health.tone !== 'green' &&
            // "You can still load it" doesn't apply to a game that isn't installed.
            !(missing && health.tone === 'gray') && (
              <div className={`callout ${health.tone}`}>
                <AlertTriangle size={16} />
                <span>{health.detail}</span>
              </div>
            )
          )}
          {ownerOnly && onlineMod && (
            <div className="callout gray">
              <Lock size={16} />
              <span>
                Only you can load this mod while it's {STATUS_META[onlineMod.status].label}. Mark it Working in the Owner Panel to let everyone
                load it.
              </span>
            </div>
          )}
          {onlineMod?.notes && (
            <div className="callout blue">
              <Info size={16} />
              <span>{onlineMod.notes}</span>
            </div>
          )}
          {mod && <AuthorCard mod={mod} />}
          {mod?.game.graphics && <GraphicsCard graphics={mod.game.graphics} proc={proc} source={game.source} />}
          {mod && health && <VersionCard game={game} health={health} />}
          <AboutCard game={game} details={details} />
        </motion.div>
      </div>

      {mod && <ReportDialog open={reportOpen} onClose={() => setReportOpen(false)} entry={entry} />}
      {canRequest && (
        <RequestDialog open={requestOpen} onClose={() => setRequestOpen(false)} game={{ appId: game.appId!, name: game.name }} />
      )}
    </div>
  )
}
