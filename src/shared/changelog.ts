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
