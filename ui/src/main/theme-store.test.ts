import { mkdtempSync, readFileSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { beforeEach, describe, expect, it } from 'vitest'
import { loadTheme, saveTheme } from './theme-store'

describe('theme store', () => {
  let file: string
  beforeEach(() => {
    file = join(mkdtempSync(join(tmpdir(), 'edgecross-theme-')), 'new folder', 'appearance.json')
  })

  it('follows the system until the user chooses', () => {
    expect(loadTheme(file)).toBe('system')
  })

  it('remembers the choice', () => {
    saveTheme(file, 'dark')
    expect(loadTheme(file)).toBe('dark')
    saveTheme(file, 'light')
    expect(loadTheme(file)).toBe('light')
    expect(JSON.parse(readFileSync(file, 'utf8'))).toEqual({ theme: 'light' })
  })

  it.each(['', '{"theme":', 'null', '[]', '{"theme":"purple"}', '{"theme":3}'])(
    'follows the system when the file holds %j',
    (text) => {
      saveTheme(file, 'dark')
      writeFileSync(file, text)
      expect(loadTheme(file)).toBe('system')
    }
  )
})
