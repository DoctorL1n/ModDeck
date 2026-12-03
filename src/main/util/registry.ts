import { execFile } from 'node:child_process'

function reg(args: string[]): Promise<string> {
  return new Promise((resolve) => {
    execFile('reg.exe', args, { windowsHide: true, maxBuffer: 16 * 1024 * 1024 }, (err, stdout) => {
      resolve(err ? '' : stdout)
    })
  })
}

const VALUE_LINE = /^\s{4}(.+?)\s{4}(REG_[A-Z_]+)\s{4}(.*)$/

/** Reads one registry value, or undefined if the key/value doesn't exist. */
export async function regValue(key: string, name: string): Promise<string | undefined> {
  const out = await reg(['query', key, '/v', name])
  for (const line of out.split(/\r?\n/)) {
    const m = line.match(VALUE_LINE)
    if (m && m[1].toLowerCase() === name.toLowerCase()) return m[3].trim()
  }
  return undefined
}

/** Recursively reads a registry key. Returns subkey path -> { valueName: value }. */
export async function regTree(key: string): Promise<Map<string, Record<string, string>>> {
  const out = await reg(['query', key, '/s'])
  const result = new Map<string, Record<string, string>>()
  let current: Record<string, string> | null = null
  for (const line of out.split(/\r?\n/)) {
    if (line.startsWith('HKEY_')) {
      current = {}
      result.set(line.trim(), current)
      continue
    }
    const m = line.match(VALUE_LINE)
    if (m && current) current[m[1].toLowerCase()] = m[3].trim()
  }
  return result
}
