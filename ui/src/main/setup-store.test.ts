import { mkdtempSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { describe, expect, it } from 'vitest'
import { loadSetupDone, saveSetupDone } from './setup-store'

const file = (): string => join(mkdtempSync(join(tmpdir(), 'edgecross-setup-')), 'ui', 'setup.json')

describe('setup store', () => {
  it('is not done the first time', () => {
    expect(loadSetupDone(file())).toBe(false)
  })

  it('remembers that it was done, and that it should run again', () => {
    const path = file()
    saveSetupDone(path, true)
    expect(loadSetupDone(path)).toBe(true)
    saveSetupDone(path, false)
    expect(loadSetupDone(path)).toBe(false)
  })

  it('treats a damaged file as not done', () => {
    const path = file()
    saveSetupDone(path, true)
    writeFileSync(path, '{ broken')
    expect(loadSetupDone(path)).toBe(false)
  })
})
