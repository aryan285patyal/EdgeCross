import { useState } from 'react'
import type { EngineSnapshot, LinkInfo, NearbyAnswer, NearbyDevice, PairedDevice } from '@shared/engine-status'
import { Button } from '../components/Button'
import { Card } from '../components/Card'
import { Dialog } from '../components/Dialog'
import { EngineBadge } from '../components/EngineBadge'
import { StatusBadge } from '../components/StatusBadge'
import { TextField } from '../components/TextField'
import { useNearbyDevices } from '../hooks'
import './DevicesScreen.css'

interface DevicesScreenProps {
  snapshot: EngineSnapshot
  /** Opens the pairing screen; with an address, to enter a code for it. */
  onPair: (address: string) => void
}

export function DevicesScreen({ snapshot, onPair }: DevicesScreenProps): React.JSX.Element {
  const { status } = snapshot
  const devices = status.state === 'connected' ? status.devices : undefined
  // Engines that pair can also look for computers (docs/discovery.md).
  const nearby = useNearbyDevices(devices !== undefined)
  return (
    <>
      <Card title="This computer" aside={<EngineBadge status={status} />}>
        <EngineDetails snapshot={snapshot} />
      </Card>
      <Card
        title="Paired computers"
        aside={devices?.length ? null : <StatusBadge tone="neutral">None yet</StatusBadge>}
      >
        {devices === undefined ? (
          <p className="muted">The paired computers show here while the engine runs.</p>
        ) : devices.length === 0 ? (
          <p className="muted">
            Pair this computer with another one to share the keyboard and mouse. Pick one found on this network below,
            or add one by its address.
          </p>
        ) : (
          <PairedDevices devices={devices} link={status.state === 'connected' ? status.link : undefined} />
        )}
      </Card>
      {devices !== undefined ? <NearbyCard nearby={nearby} onPair={onPair} /> : null}
    </>
  )
}

function NearbyCard({
  nearby,
  onPair
}: {
  nearby: NearbyAnswer | null
  onPair: (address: string) => void
}): React.JSX.Element {
  const unpaired = nearby?.devices.filter((device) => !device.paired) ?? []
  return (
    <Card
      title="On this network"
      aside={
        nearby?.error ? (
          <StatusBadge tone="bad">Not looking</StatusBadge>
        ) : (
          <StatusBadge tone="wait">Looking</StatusBadge>
        )
      }
    >
      {nearby?.error ? (
        <p role="alert">{nearby.error}</p>
      ) : unpaired.length === 0 ? (
        <p className="muted">
          No other computer with EdgeCross yet. Start EdgeCross on the other computer; it shows up here within a few
          seconds if it is on the same network.
        </p>
      ) : (
        <ul className="paired-devices" aria-label="Computers on this network">
          {unpaired.map((device) => (
            <NearbyEntry key={device.id} device={device} onPair={onPair} />
          ))}
        </ul>
      )}
      {window.edgecross.platform === 'win32' ? <FirewallNote /> : null}
      <p className="muted">
        Not listed, for example over Tailscale or another network? Pair it by its IP address or name.
      </p>
      <div>
        <Button onClick={() => onPair('')}>Add by address</Button>
      </div>
    </Card>
  )
}

function NearbyEntry({
  device,
  onPair
}: {
  device: NearbyDevice
  onPair: (address: string) => void
}): React.JSX.Element {
  return (
    <li>
      <span className="paired-device-name">{device.name}</span>
      <code>{device.ip}</code>
      {device.compatible ? null : (
        <StatusBadge tone="bad">
          {`EdgeCross ${device.appVersion || 'version'} does not work with this one`}
        </StatusBadge>
      )}
      <Button variant="primary" disabled={!device.address} onClick={() => device.address && onPair(device.address)}>
        Pair
      </Button>
    </li>
  )
}

/** Windows asks once whether EdgeCross may use the network; this says what to choose. */
function FirewallNote(): React.JSX.Element {
  return (
    <p className="devices-note">
      The first time, Windows asks whether EdgeCross may use the network. Choose <strong>Allow</strong> for private
      networks: EdgeCross uses it only to find and reach your own computers. If you chose otherwise, allow{' '}
      <code>edgecross-engine</code> in Windows Security, under <em>Firewall &amp; network protection</em>.
    </p>
  )
}

function linkBadge(device: PairedDevice, link: LinkInfo | undefined): React.JSX.Element {
  // Older engines do not say which device is connected; its name tells.
  const connected =
    device.connected ?? (link !== undefined && link.phase !== 'disconnected' && link.peer === device.name)
  if (!connected) return <StatusBadge tone="neutral">Not connected</StatusBadge>
  const latency = typeof device.latencyMs === 'number' ? ` · ${formatLatency(device.latencyMs)}` : ''
  return <StatusBadge tone="ok">{`Connected${latency}`}</StatusBadge>
}

export function formatLatency(milliseconds: number): string {
  if (milliseconds < 1) return 'under 1 ms'
  return `${milliseconds < 10 ? milliseconds.toFixed(1) : Math.round(milliseconds)} ms`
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
