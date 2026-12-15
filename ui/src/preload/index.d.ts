import type { EngineSnapshot } from '../shared/engine-status'
import type { ThemeChoice } from '../shared/theme'

export interface EdgeCrossApi {
  getEngineSnapshot(): Promise<EngineSnapshot>
  onEngineSnapshot(listener: (snapshot: EngineSnapshot) => void): () => void
  fixProblem(): Promise<void>
  openMainWindow(): void
  getTheme(): Promise<ThemeChoice>
  setTheme(theme: ThemeChoice): Promise<void>
  minimizeWindow(): void
  toggleMaximizeWindow(): void
  closeWindow(): void
  isWindowMaximized(): Promise<boolean>
  onWindowMaximized(listener: (maximized: boolean) => void): () => void
}

declare global {
  interface Window {
    edgecross: EdgeCrossApi
  }
}
