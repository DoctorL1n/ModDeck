import type { ModDeckApi } from '../shared/types'

declare global {
  interface Window {
    moddeck: ModDeckApi
  }
}

export {}
