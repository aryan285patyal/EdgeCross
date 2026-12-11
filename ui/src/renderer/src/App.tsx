import { useEffect, useState } from 'react'
import type { EngineSnapshot } from '@shared/engine-status'

function useEngineSnapshot(): EngineSnapshot | null {
  const [snapshot, setSnapshot] = useState<EngineSnapshot | null>(null)
  useEffect(() => {
    let active = true
    void window.edgecross.getEngineSnapshot().then((initial) => {
      if (active) setSnapshot(initial)
    })
    const unsubscribe = window.edgecross.onEngineSnapshot(setSnapshot)
    return () => {
      active = false
      unsubscribe()
    }
  }, [])
  return snapshot
}

function EngineCard({ snapshot }: { snapshot: EngineSnapshot }): React.JSX.Element {
  const { status, endpoint } = snapshot
  switch (status.state) {
    case 'connected':
      return (
        <section className="card" data-state="connected">
          <span className="dot" aria-hidden />
          <div>
            <h2>Engine connected</h2>
            <p className="detail">Version {status.version}</p>
          </div>
        </section>
      )
    case 'not-running':
      return (
        <section className="card" data-state="not-running">
          <span className="dot" aria-hidden />
          <div>
            <h2>Engine not running</h2>
            <p className="detail">
              Start <code>edgecross-engine</code>. This screen updates on its own.
            </p>
            <p className="hint" title={status.reason}>
              Looking for it at <code>{endpoint}</code>
            </p>
          </div>
        </section>
      )
    case 'connecting':
      return (
        <section className="card" data-state="connecting">
          <span className="dot" aria-hidden />
          <div>
            <h2>Connecting to engine…</h2>
          </div>
        </section>
      )
  }
}

export default function App(): React.JSX.Element {
  const snapshot = useEngineSnapshot()
  return (
    <main className="app">
      <header>
        <h1>EdgeCross</h1>
        <p className="tagline">One keyboard and mouse, every screen.</p>
      </header>
      {snapshot ? <EngineCard snapshot={snapshot} /> : null}
    </main>
  )
}
