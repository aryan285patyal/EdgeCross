import { resolve } from 'node:path'
import react from '@vitejs/plugin-react'
import { defineConfig } from 'vitest/config'

// Component tests (*.test.tsx) choose jsdom with a comment on their first line.
export default defineConfig({
  plugins: [react()],
  resolve: {
    alias: { '@shared': resolve(import.meta.dirname, 'src/shared') }
  },
  test: {
    include: ['src/**/*.test.{ts,tsx}'],
    environment: 'node',
    css: true // contrast.test.ts reads the colors
  }
})
