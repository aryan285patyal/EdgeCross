import { join } from 'node:path'
import { describe, expect, it } from 'vitest'
import { installedEngine } from './installed-engine'

describe('installedEngine', () => {
  const folder = join('/opt', 'EdgeCross')

  it('finds the engine next to the app', () => {
    const exists = (file: string): boolean => file === join(folder, 'edgecross-engine')
    expect(installedEngine(join(folder, 'edgecross-ui'), 'linux', exists)).toBe(join(folder, 'edgecross-engine'))
  })

  it('looks for the .exe on Windows', () => {
    const exists = (file: string): boolean => file.endsWith('edgecross-engine.exe')
    expect(installedEngine(join(folder, 'EdgeCross.exe'), 'win32', exists)).toBe(join(folder, 'edgecross-engine.exe'))
  })

  it('is null while developing, without an installed engine', () => {
    expect(installedEngine(join(folder, 'electron'), 'linux', () => false)).toBeNull()
  })
})
