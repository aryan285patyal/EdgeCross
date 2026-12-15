import { describe, expect, it } from 'vitest'
import { diagnosticsFile, diagnosticsFileName } from './diagnostics'

describe('diagnostics', () => {
  it('names the file after the day', () => {
    expect(diagnosticsFileName(new Date(2026, 0, 5, 23, 59))).toBe('edgecross-diagnostics-2026-01-05.json')
  })

  it('adds the versions of the app to what the engine gathered', () => {
    const file = diagnosticsFile({ format: 1, engine: { version: '0.1.0' } }, { version: '0.1.0', electron: '39.0.0' })
    expect(JSON.parse(file)).toEqual({
      format: 1,
      engine: { version: '0.1.0' },
      ui: { version: '0.1.0', electron: '39.0.0' }
    })
    expect(file.endsWith('}\n')).toBe(true)
  })
})
