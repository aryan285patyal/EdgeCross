// Runs in the sandboxed renderer before the page loads. Exposes a minimal,
// typed API instead of giving the page access to Node or Electron.
import { contextBridge, ipcRenderer, type IpcRendererEvent } from 'electron'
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

/** Calls `listener` with every message on `channel`. Returns an unsubscribe function. */
function subscribe<T>(channel: string, listener: (value: T) => void): () => void {
  const handler = (_event: IpcRendererEvent, value: T): void => listener(value)
  ipcRenderer.on(channel, handler)
  return () => ipcRenderer.removeListener(channel, handler)
}

const api = {
  getEngineSnapshot: (): Promise<EngineSnapshot> => ipcRenderer.invoke('engine:get-snapshot'),

  /** Calls `listener` on every engine status change. Returns an unsubscribe function. */
  onEngineSnapshot: (listener: (snapshot: EngineSnapshot) => void): (() => void) =>
    subscribe('engine:snapshot', listener),

  /** Runs the fix for the engine's current problem: opens its link, or asks the engine. */
  fixProblem: (): Promise<void> => ipcRenderer.invoke('problem:fix'),
  /** Opens the settings window, or brings it to the front. */
  openMainWindow: (): void => ipcRenderer.send('window:open-main'),

  /** Pairing (docs/pairing.md). Each resolves to `{ error }` with a sentence for the user if the engine refused. */
  showPairingCode: (): Promise<EngineAnswer> => ipcRenderer.invoke('pairing:show-code'),
  enterPairingCode: (address: string, code: string): Promise<EngineAnswer> =>
    ipcRenderer.invoke('pairing:enter-code', address, code),
  cancelPairing: (): Promise<EngineAnswer> => ipcRenderer.invoke('pairing:cancel'),
  removeDevice: (id: string): Promise<EngineAnswer> => ipcRenderer.invoke('devices:remove', id),
  /** The monitors of every paired computer and where they are (docs/layout.md). */
  getLayout: (): Promise<LayoutAnswer> => ipcRenderer.invoke('layout:get'),
  /** Saves the layout here and shares it with the paired computers. */
  setLayout: (placements: Placement[]): Promise<EngineAnswer> => ipcRenderer.invoke('layout:set', placements),
  getSettings: (): Promise<SettingsAnswer> => ipcRenderer.invoke('settings:get'),
  isSetupDone: (): Promise<boolean> => ipcRenderer.invoke('setup:get'),
  setSetupDone: (done: boolean): Promise<void> => ipcRenderer.invoke('setup:set', done),
  exportDiagnostics: (): Promise<DiagnosticsAnswer> => ipcRenderer.invoke('diagnostics:export'),
  setSettings: (changes: SettingsChanges): Promise<EngineAnswer> => ipcRenderer.invoke('settings:set', changes),
  /** The computers found on the network; starts looking if the engine does not yet (docs/discovery.md). */
  nearbyDevices: (): Promise<NearbyAnswer> => ipcRenderer.invoke('devices:nearby'),
  /** "win32", "linux", ...: some explanations differ. */
  platform: process.platform as string,
  /** This device's host name and IPv4 addresses, for the other device. */
  getThisDevice: (): Promise<ThisDevice> => ipcRenderer.invoke('device:this'),
  /** Calls `listener` when the app wants a screen shown, such as "pairing". */
  onShowScreen: (listener: (screen: string) => void): (() => void) => subscribe('screen:show', listener),

  getTheme: (): Promise<ThemeChoice> => ipcRenderer.invoke('theme:get'),
  /** Applies the theme and remembers it. */
  setTheme: (theme: ThemeChoice): Promise<void> => ipcRenderer.invoke('theme:set', theme),

  minimizeWindow: (): void => ipcRenderer.send('window:minimize'),
  toggleMaximizeWindow: (): void => ipcRenderer.send('window:toggle-maximize'),
  closeWindow: (): void => ipcRenderer.send('window:close'),
  isWindowMaximized: (): Promise<boolean> => ipcRenderer.invoke('window:is-maximized'),
  onWindowMaximized: (listener: (maximized: boolean) => void): (() => void) =>
    subscribe('window:maximized', listener)
}

contextBridge.exposeInMainWorld('edgecross', api)

export type EdgeCrossApi = typeof api
