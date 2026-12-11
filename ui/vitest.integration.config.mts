import { defineConfig } from 'vitest/config'

// Runs the UI's engine client against the real edgecross-engine binary.
// Set ENGINE_BIN to the built executable before running.
export default defineConfig({
  test: {
    include: ['tests/integration/**/*.test.ts'],
    environment: 'node',
    testTimeout: 20_000
  }
})
