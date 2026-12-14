import { useState } from 'react'
import type { EngineSnapshot } from '@shared/engine-status'
import { Button } from '../components/Button'
import { Card } from '../components/Card'
import { Dialog } from '../components/Dialog'
import { EngineBadge } from '../components/EngineBadge'
import { StatusBadge } from '../components/StatusBadge'
import { TextField } from '../components/TextField'

export function DevicesScreen({ snapshot }: { snapshot: EngineSnapshot }): React.JSX.Element {
  return (
    <>
      <Card title="This computer" aside={<EngineBadge status={snapshot.status} />}>
        <EngineDetails snapshot={snapshot} />
      </Card>
      <Card title="Other computers" aside={<StatusBadge tone="neutral">None yet</StatusBadge>}>
        <p className="muted">
          This version cannot pair computers yet. Connect two of them with a link file for now.
        </p>
      </Card>
    </>
  )
}

function EngineDetails({ snapshot: { status, endpoint } }: { snapshot: EngineSnapshot }): React.JSX.Element {
  switch (status.state) {
    case 'connecting':
      return <p className="muted">Looking for the engine.</p>
    case 'connected':
      return <p className="muted">Version {status.version}</p>
    case 'not-running':
      return <MissingEngine endpoint={endpoint} reason={status.reason} />
  }
}

interface MissingEngineProps {
  endpoint: string
  /** Why the last try to reach it failed. */
  reason: string
}

function MissingEngine(props: MissingEngineProps): React.JSX.Element {
  const [explaining, setExplaining] = useState(false)
  return (
    <>
      <p className="muted">The engine shares the keyboard and mouse in the background. Nothing is shared without it.</p>
      <Button variant="primary" onClick={() => setExplaining(true)}>
        How to start it
      </Button>
      {explaining ? <StartEngineDialog {...props} onClose={() => setExplaining(false)} /> : null}
    </>
  )
}

function StartEngineDialog({
  endpoint,
  reason,
  onClose
}: MissingEngineProps & { onClose: () => void }): React.JSX.Element {
  return (
    <Dialog
      title="Start the engine"
      onClose={onClose}
      actions={
        <Button variant="primary" onClick={onClose}>
          Close
        </Button>
      }
    >
      <p>
        Run <code>edgecross-engine</code> on this computer. This window notices it within a few seconds.
      </p>
      <TextField
        label="Address"
        hint="This window looks for the engine here."
        monospace
        readOnly
        value={endpoint}
      />
      <p className="muted">Last try: {reason}</p>
    </Dialog>
  )
}
