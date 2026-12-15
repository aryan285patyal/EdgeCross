import type {
  EngineAnswer,
  EngineSnapshot,
  LayoutAnswer,
  NearbyAnswer,
  Placement,
  SettingsAnswer,
  SettingsChanges,
  ThisDevice
} from '../shared/engine-status'
import type { DiagnosticsAnswer } from '../shared/diagnostics'
import type { ThemeChoice } from '../shared/theme'

export interface EdgeCrossApi {
  getEngineSnapshot(): Promise<EngineSnapshot>
  onEngineSnapshot(listener: (snapshot: EngineSnapshot) => void): () => void
  fixProblem(): Promise<void>
  openMainWindow(): void
  showPairingCode(): Promise<EngineAnswer>
  enterPairingCode(address: string, code: string): Promise<EngineAnswer>
  cancelPairing(): Promise<EngineAnswer>
  removeDevice(id: string): Promise<EngineAnswer>
  getLayout(): Promise<LayoutAnswer>
  setLayout(placements: Placement[]): Promise<EngineAnswer>
  getSettings(): Promise<SettingsAnswer>
  /** Whether the first-run setup was finished. */
  isSetupDone(): Promise<boolean>
  setSetupDone(done: boolean): Promise<void>
  exportDiagnostics(): Promise<DiagnosticsAnswer>
  setSettings(changes: SettingsChanges): Promise<EngineAnswer>
  nearbyDevices(): Promise<NearbyAnswer>
  readonly platform: string
  getThisDevice(): Promise<ThisDevice>
  onShowScreen(listener: (screen: string) => void): () => void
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
