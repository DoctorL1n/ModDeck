// ModDeck's own changelog. The newest entry is shown in the "What's new" popup after an update.
// Add an entry for every released version (it must match package.json's version to be shown).

export interface AppChangelogEntry {
  version: string
  date: string
  /** One-line summary shown under the title. */
  headline?: string
  notes: string[]
}

export const APP_CHANGELOG: AppChangelogEntry[] = [
  {
    version: '0.3.5',
    date: '2026-12-05',
    headline: 'A new SQUIRT GAME mod, and fixes for IN HEAT and Sex-Pop Demon Hunters.',
    notes: [
      'New: a mod for SQUIRT GAME (beta). Press INSERT in the game to win the minigames or have them played for you, turn on No fail, change your hearts and score, and open the whole gallery.',
      "Sex-Pop Demon Hunters mod 0.1.1: clicks in the mod menu no longer press the game's button underneath when you close the menu, and the Win button says why it's off.",
      'IN HEAT mod 0.3.1 and Sex-Pop Demon Hunters mod 0.1.1: ModDeck no longer shows a wrong OpenGL warning after a slow first start.',
      'In the IN HEAT and Sex-Pop Demon Hunters menus, clicking the menu without dragging it no longer saves its position, so it stays centered.'
    ]
  },
  {
    version: '0.3.4',
    date: '2026-12-05',
    headline: 'Artwork for every game, and themes that color the whole app.',
    notes: [
      "Newer games, like Sex-Pop Demon Hunters, now show their artwork on every PC, also when they aren't installed.",
      'A game without artwork now gets a small letter icon in the sidebar instead of a wide block.',
      "When Steam has no logo for a game, the big card on the home page shows the game's name instead.",
      'Every theme now colors the whole app, including the bar under the big game card, the bar with the Load button on game pages, menus and notifications.',
      'An empty Unsupported list now says why: every game ModDeck found has a mod, or it found no games at all.',
      'With one game found, ModDeck now says "1 game" instead of "1 games".'
    ]
  },
  {
    version: '0.3.3',
    date: '2026-12-05',
    headline: 'See every game with a mod, and cancel a launch any time.',
    notes: [
      "The Supported tab now shows every game ModDeck has a mod for, even if it isn't installed. Click one and \"Get on Steam\" opens it in Steam.",
      'If you cancel the launch in Steam (for example in its "choose a launch option" window), ModDeck stops waiting for the game.',
      'While Steam asks how to start the game, ModDeck tells you to pick an option in Steam. You can also click Cancel in ModDeck to stop waiting.',
      'The changelog button has a new icon, and the buttons at the top sit closer together.'
    ]
  },
  {
    version: '0.3.2',
    date: '2026-12-05',
    headline: 'Clearer mod status.',
    notes: [
      'A mod whose author hasn\'t set a status yet now says "Status not set" instead of "Working". You can still load it. Please report anything that breaks.',
      "If ModDeck can't reach the server, it can't check the status, so mods show as Working, as before.",
      'On a game page, the mod status, the build numbers and the buttons no longer run into each other in a small window.'
    ]
  },
  {
    version: '0.3.1',
    date: '2026-12-05',
    headline: 'Settings, with six color themes.',
    notes: [
      'New Settings button (the gear) at the top, between the bell and the bug report button.',
      'Pick a theme: ModDeck, Midnight (pure black for OLED screens), Ocean, Rose, Aurora or Sunset. It changes right away and is remembered.',
      'Turn things on or off: animations, the logo intro at startup, news pop-ups, and this "What\'s new" window after updates.',
      'Settings are saved on this PC. "Reset to defaults" puts everything back.'
    ]
  },
  {
    version: '0.3.0',
    date: '2026-12-05',
    headline: 'Mods now update without a ModDeck update, and there is a news bell.',
    notes: [
      'When a mod gets a new version, ModDeck downloads it the first time you load that mod. You no longer have to wait for a new ModDeck installer.',
      'Every downloaded mod is checked before it loads: it must be signed by the mod author and match that signature exactly, or ModDeck refuses it.',
      'The game page shows when a download is needed and how big it is. The Load button shows the download progress.',
      'New bell at the top: news and mod updates from the mod author, with a badge for anything you have not read yet.',
      'ModDeck checks for mod updates and news when it starts, every 30 minutes and when you click Rescan. Offline, it keeps using the mods it already has.'
    ]
  },
  {
    version: '0.2.2',
    date: '2026-12-04',
    headline: 'A new mod for Sex-Pop Demon Hunters.',
    notes: [
      'New mod: Sex-Pop Demon Hunters Mod Menu 0.1.0. Load it from the game page, then press INSERT in-game to open the menu.',
      'Win any minigame instantly, have every minigame won a moment after it starts, or turn on Autoplay and let the mod play the rhythm game, Boss Fight, Arm Wrestling, Neon Bar, Gym, Slaps and Puzzle for you.',
      'Also in the menu: rhythm-game cheats (no damage, Ultimate always ready), a stats and items editor that backs up your save first, the full gallery, an FPS unlocker and an FPS counter.',
      'Most features are marked beta until they have been tested in every minigame. Report anything that breaks from the game page.'
    ]
  },
  {
    version: '0.2.1',
    date: '2026-12-03',
    headline: 'Sign in with Discord or continue as a guest.',
    notes: [
      'When ModDeck opens, you now choose: sign in with Discord, or continue as a guest.',
      'Guests can browse their games, see mod requests and load mods. Reporting problems, requesting mods and voting still need Discord. You can sign in any time from the top bar.',
      'ModDeck remembers your choice. Log out to see the choice again.'
    ]
  },
  {
    version: '0.2.0',
    date: '2026-12-03',
    headline: 'Auto-updates, graphics checks and a new IN HEAT menu.',
    notes: [
      'ModDeck now updates itself when it starts: a newer version is downloaded, checked and installed, then ModDeck reopens.',
      'While ModDeck is open it checks again every 30 minutes. When a new version is out, a download button appears at the top next to the bug report button. Click it, then "Restart to update".',
      "A \"What's new\" popup like this one appears after each update. Pick \"Never show again\" to hide it until the next version.",
      "While a mod is marked Testing or Broken, only its author can load it. The game page says why, and you can load it as soon as it's marked Working.",
      'Game pages show which graphics API the mod needs (DirectX 11 or 12), with the launch option to copy.',
      "If a game runs on Vulkan or OpenGL, ModDeck tells you why the in-game menu doesn't show and how to fix it.",
      'IN HEAT mod 0.3.0: a redesigned, draggable menu with search, features sorted by game mode, and new features.'
    ]
  },
  {
    version: '0.1.0',
    date: '2026-12-02',
    notes: [
      'First version of ModDeck: scans your drives for Steam, Epic, GOG and other games.',
      'Discord login, mod status, bug reports, mod requests and the IN HEAT mod.'
    ]
  }
]
