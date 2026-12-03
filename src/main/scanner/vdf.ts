// Minimal parser for Valve's text KeyValues format (libraryfolders.vdf, appmanifest_*.acf).
// Keys are lower-cased so lookups don't depend on Valve's inconsistent casing.

export type VdfValue = string | VdfObject
export interface VdfObject {
  [key: string]: VdfValue
}

export function parseVdf(text: string): VdfObject {
  const root: VdfObject = {}
  const stack: VdfObject[] = [root]
  let pendingKey: string | null = null
  let i = 0
  const n = text.length

  const readQuoted = (): string => {
    i++ // opening quote
    let out = ''
    while (i < n) {
      const c = text[i]
      if (c === '\\' && i + 1 < n) {
        const next = text[i + 1]
        out += next === 'n' ? '\n' : next === 't' ? '\t' : next
        i += 2
        continue
      }
      if (c === '"') {
        i++
        break
      }
      out += c
      i++
    }
    return out
  }

  const readBare = (): string => {
    const start = i
    while (i < n && !/[\s{}"]/.test(text[i])) i++
    return text.slice(start, i)
  }

  while (i < n) {
    const c = text[i]
    if (c === ' ' || c === '\t' || c === '\r' || c === '\n') {
      i++
      continue
    }
    if (c === '/' && text[i + 1] === '/') {
      while (i < n && text[i] !== '\n') i++
      continue
    }
    if (c === '[') {
      // Platform conditionals such as [$WIN32] - ignored.
      while (i < n && text[i] !== ']') i++
      i++
      continue
    }
    if (c === '{') {
      i++
      const obj: VdfObject = {}
      if (pendingKey !== null) {
        stack[stack.length - 1][pendingKey.toLowerCase()] = obj
        pendingKey = null
      }
      stack.push(obj)
      continue
    }
    if (c === '}') {
      i++
      if (stack.length > 1) stack.pop()
      pendingKey = null
      continue
    }
    const token = c === '"' ? readQuoted() : readBare()
    if (pendingKey === null) {
      pendingKey = token
    } else {
      stack[stack.length - 1][pendingKey.toLowerCase()] = token
      pendingKey = null
    }
  }
  return root
}

export function vdfObj(o: VdfValue | undefined, key: string): VdfObject | undefined {
  if (!o || typeof o === 'string') return undefined
  const v = o[key.toLowerCase()]
  return v && typeof v === 'object' ? v : undefined
}

export function vdfStr(o: VdfValue | undefined, key: string): string | undefined {
  if (!o || typeof o === 'string') return undefined
  const v = o[key.toLowerCase()]
  return typeof v === 'string' ? v : undefined
}
