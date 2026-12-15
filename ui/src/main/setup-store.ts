// Remembers whether the first-run setup was finished (docs/first-run.md). Only
// the UI needs this, so it is kept in the UI's own folder.
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs'
import { dirname } from 'node:path'

/** Whether the setup was finished. A missing or damaged file means: not yet. */
export function loadSetupDone(file: string): boolean {
  try {
    return JSON.parse(readFileSync(file, 'utf8'))?.done === true
  } catch {
    return false
  }
}

export function saveSetupDone(file: string, done: boolean): void {
  mkdirSync(dirname(file), { recursive: true })
  writeFileSync(file, JSON.stringify({ done }) + '\n')
}
