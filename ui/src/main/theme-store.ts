// Remembers which theme the user chose. Only the UI needs this, so it is kept
// in the UI's own folder and not in the engine's settings.
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs'
import { dirname } from 'node:path'
import { isThemeChoice, type ThemeChoice } from '../shared/theme'

/** The stored choice. A missing or damaged file means: follow the system. */
export function loadTheme(file: string): ThemeChoice {
  try {
    const theme: unknown = JSON.parse(readFileSync(file, 'utf8'))?.theme
    return isThemeChoice(theme) ? theme : 'system'
  } catch {
    return 'system'
  }
}

export function saveTheme(file: string, theme: ThemeChoice): void {
  mkdirSync(dirname(file), { recursive: true })
  writeFileSync(file, JSON.stringify({ theme }) + '\n')
}
