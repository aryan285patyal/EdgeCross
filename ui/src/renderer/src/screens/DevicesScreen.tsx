import { useState } from 'react'
import type { EngineSnapshot, LinkInfo, PairedDevice } from '@shared/engine-status'
import { Button } from '../components/Button'
import { Card } from '../components/Card'
import { Dialog } from '../components/Dialog'
import { EngineBadge } from '../components/EngineBadge'
import { StatusBadge } from '../components/StatusBadge'
import { TextField } from '../components/TextField'
import './DevicesScreen.css'

export function DevicesScreen({ snapshot, onPair }: { snapshot: EngineSnapshot; onPair: () => void }): React.JSX.Element {
  const { status } = snapshot
  const devices = status.state === 'connected' ? status.devices : undefined
  return (
    <>
      <Card title="This computer" aside={<EngineBadge status={status} />}>
        <EngineDetails snapshot={snapshot} />
      </Card>
      <Card
        title="Other computers"
        aside={devices?.length ? null : <StatusBadge tone="neutral">None yet</StatusBadge>}
      >
        {devices === undefined ? (
          <p className="muted">The paired computers show here while the engine runs.</p>
        ) : devices.length === 0 ? (
          <>
            <p className="muted">Pair this computer with another one to share the keyboard and mouse.</p>
            <div>
              <Button variant="primary" onClick={onPair}>
                Pair a computer
              </Button>
            </div>
          </>
        ) : (
          <PairedDevices devices={devices} link={status.state === 'connected' ? status.link : undefined} />
        )}
      </Card>
    </>
  )
}

function linkBadge(device: PairedDevice, link: LinkInfo | undefined): React.JSX.Element {
  if (link && link.phase !== 'disconnected' && link.peer === device.name) {
    return <StatusBadge tone="ok">Connected</StatusBadge>
  }
  return <StatusBadge tone="neutral">Not connected</StatusBadge>
}

function PairedDevices({ devices, link }: { devices: PairedDevice[]; link?: LinkInfo }): React.JSX.Element {
  const [removing, setRemoving] = useState<PairedDevice | null>(null)
  return (
    <>
      <ul className="paired-devices">
        {devices.map((device) => (
          <li key={device.id}>
            <span className="paired-device-name">{device.name}</span>
            {device.address ? <code>{device.address}</code> : null}
            {linkBadge(device, link)}
            <Button variant="danger" onClick={() => setRemoving(device)}>
              Remove
            </Button>
          </li>
        ))}
      </ul>
      {removing ? <RemoveDialog device={removing} onClose={() => setRemoving(null)} /> : null}
    </>
  )
}

function RemoveDialog({ device, onClose }: { device: PairedDevice; onClose: () => void }): React.JSX.Element {
  const [refusal, setRefusal] = useState<string | null>(null)
  const remove = (): void => {
    void window.edgecross.removeDevice(device.id).then((answer) => {
      if (answer.error) setRefusal(answer.error)
      else onClose()
    })
  }
  return (
    <Dialog
      title={`Remove ${device.name}?`}
      onClose={onClose}
      actions={
        <>
          <Button onClick={onClose}>Keep it</Button>
          <Button variant="danger" onClick={remove}>
            Remove
          </Button>
        </>
      }
    >
      <p>
        The two computers stop trusting each other. If they are connected, {device.name} forgets this computer too.
        To share again, pair them again.
      </p>
      {refusal ? <p role="alert">{refusal}</p> : null}
    </Dialog>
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
