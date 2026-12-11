import type { EngineSnapshot } from '../shared/engine-status'

export interface EdgeCrossApi {
  getEngineSnapshot(): Promise<EngineSnapshot>
  onEngineSnapshot(listener: (snapshot: EngineSnapshot) => void): () => void
}

declare global {
  interface Window {
    edgecross: EdgeCrossApi
  }
}
