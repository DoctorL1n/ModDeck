// Bundles scripts/test/remote.test.ts so it can run inside Electron (see run-remote-tests.cjs).
import { fileURLToPath } from 'node:url'
import { defineConfig } from 'rolldown'

const here = (p) => fileURLToPath(new URL(p, import.meta.url))

export default defineConfig({
  input: here('./remote.test.ts'),
  platform: 'node',
  external: ['electron', /^node:/],
  resolve: { alias: { '@shared': here('../../src/shared') } },
  // No .env in tests: the catalog stays offline and never calls Supabase.
  transform: { define: { 'import.meta.env': '{}' } },
  output: { file: process.env.MODDECK_TEST_OUT, format: 'cjs' }
})
