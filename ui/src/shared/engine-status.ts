// What the UI knows about the engine. Shared by the main process, preload and renderer.

export type EngineStatus =
  | { state: 'connecting' }
  | { state: 'connected'; version: string }
  | { state: 'not-running'; reason: string }

export interface EngineSnapshot {
  /** The named pipe / Unix socket the UI connects to. */
  endpoint: string
  status: EngineStatus
}
