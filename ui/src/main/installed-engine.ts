// The installers put the engine next to the app (docs/release.md). The app
// starts it when it is not running, so opening EdgeCross is enough.
import { spawn } from 'node:child_process'
import { existsSync } from 'node:fs'
import { dirname, join } from 'node:path'

/** The engine installed next to the app, or null when there is none, as while developing. */
export function installedEngine(
  appExecutable: string,
  platform: string,
  exists: (file: string) => boolean = existsSync
): string | null {
  const file = join(dirname(appExecutable), platform === 'win32' ? 'edgecross-engine.exe' : 'edgecross-engine')
  return exists(file) ? file : null
}

/** Starts the engine on its own, so it keeps running after the app closes. */
export function startEngine(file: string): void {
  const engine = spawn(file, [], { detached: true, stdio: 'ignore', windowsHide: true })
  engine.on('error', () => {}) // the window then says that the engine does not run
  engine.unref()
}
