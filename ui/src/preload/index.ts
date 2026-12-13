// Runs in the sandboxed renderer before the page loads. Exposes a minimal,
// typed API instead of giving the page access to Node or Electron.
import { contextBridge, ipcRenderer, type IpcRendererEvent } from 'electron'
import type { EngineSnapshot } from '../shared/engine-status'

const api = {
  getEngineSnapshot: (): Promise<EngineSnapshot> => ipcRenderer.invoke('engine:get-snapshot'),

  /** Calls `listener` on every engine status change. Returns an unsubscribe function. */
  onEngineSnapshot: (listener: (snapshot: EngineSnapshot) => void): (() => void) => {
    const handler = (_event: IpcRendererEvent, snapshot: EngineSnapshot): void => listener(snapshot)
    ipcRenderer.on('engine:snapshot', handler)
    return () => ipcRenderer.removeListener('engine:snapshot', handler)
  }
}

contextBridge.exposeInMainWorld('edgecross', api)

export type EdgeCrossApi = typeof api
