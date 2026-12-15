import { useEffect, useState, type FormEvent } from 'react'
import type { EngineAnswer, EngineSnapshot, NearbyDevice, PairingInfo, ThisDevice } from '@shared/engine-status'
import { Button } from '../components/Button'
import { Card } from '../components/Card'
import { StatusBadge } from '../components/StatusBadge'
import { TextField } from '../components/TextField'
import { useNearbyDevices } from '../hooks'
import './PairingScreen.css'

interface PairingScreenProps {
  snapshot: EngineSnapshot
  /** The other computer's address to start with, such as one found on the network. */
  address?: string
}

/** Pairs this computer with another one: one shows a code, the other enters it (docs/pairing.md). */
export function PairingScreen({ snapshot, address = '' }: PairingScreenProps): React.JSX.Element {
  const { status } = snapshot
  if (status.state !== 'connected') {
    return (
      <Card title="Pairing">
        <p className="muted">Pairing needs the engine. Start it, then come back here.</p>
      </Card>
    )
  }
  if (!status.pairing) {
    return (
      <Card title="Pairing">
        <p className="muted">This engine cannot pair computers. Update EdgeCross on this computer.</p>
      </Card>
    )
  }
  return <Pairing pairing={status.pairing} address={address} />
}

function Pairing({ pairing, address }: { pairing: PairingInfo; address: string }): React.JSX.Element {
  const [refusal, setRefusal] = useState<string | null>(null)
  const run = (request: () => Promise<EngineAnswer>): void => {
    setRefusal(null)
    void request().then((answer) => setRefusal(answer.error ?? null))
  }
  const cancel = (): void => run(() => window.edgecross.cancelPairing())
  const note = refusal ? (
    <p className="pairing-note" role="alert">
      {refusal}
    </p>
  ) : null

  switch (pairing.state) {
    case 'showing':
      return (
        <Card title="Enter this code on the other computer" aside={<StatusBadge tone="wait">Waiting</StatusBadge>}>
          {pairing.message ? <p role="alert">{pairing.message}</p> : null}
          <p className="pairing-code" aria-label={`Code ${pairing.code ?? ''}`}>
            {pairing.code}
          </p>
          <ThisDeviceAddresses />
          {note}
          <div className="pairing-actions">
            <Button onClick={cancel}>Cancel</Button>
          </div>
        </Card>
      )
    case 'connecting':
      return (
        <Card title="Pairing" aside={<StatusBadge tone="wait">Checking the code</StatusBadge>}>
          <p className="muted">The two computers compare their codes. This takes a moment.</p>
          {note}
          <div className="pairing-actions">
            <Button onClick={cancel}>Cancel</Button>
          </div>
        </Card>
      )
    case 'paired':
      return (
        <Card title={`Paired with ${pairing.device ?? 'the other computer'}`} aside={<StatusBadge tone="ok">Paired</StatusBadge>}>
          <p className="muted">
            The two computers trust each other now, also after restarts. They connect by themselves.
          </p>
          <div className="pairing-actions">
            <Button variant="primary" onClick={cancel}>
              Done
            </Button>
          </div>
        </Card>
      )
    case 'failed':
      return (
        <Card title="Pairing did not work" aside={<StatusBadge tone="bad">Not paired</StatusBadge>}>
          <p role="alert">{pairing.message}</p>
          {note}
          <div className="pairing-actions">
            <Button variant="primary" onClick={cancel}>
              Try again
            </Button>
          </div>
        </Card>
      )
    case 'idle':
      return (
        <>
          <Card title="Show a code here">
            <p className="muted">Then enter the code on the other computer, with this computer&apos;s address.</p>
            <div className="pairing-actions">
              <Button variant="primary" onClick={() => run(() => window.edgecross.showPairingCode())}>
                Show a code
              </Button>
            </div>
          </Card>
          <EnterCode
            initialAddress={address}
            onEnter={(entered, code) => run(() => window.edgecross.enterPairingCode(entered, code))}
          />
          {note}
        </>
      )
  }
}

function EnterCode({
  initialAddress,
  onEnter
}: {
  initialAddress: string
  onEnter: (address: string, code: string) => void
}): React.JSX.Element {
  const [address, setAddress] = useState(initialAddress)
  const nearby = useNearbyDevices(true)
  const picks = (nearby?.devices ?? []).filter(
    (device): device is NearbyDevice & { address: string } => !device.paired && device.address !== undefined
  )
  const [code, setCode] = useState('')
  const submit = (event: FormEvent): void => {
    event.preventDefault()
    onEnter(address.trim(), code.trim())
  }
  return (
    <Card title="Enter a code from the other computer">
      <form className="pairing-form" onSubmit={submit}>
        <TextField
          label="Address of the other computer"
          hint="Its IP address or name, as it shows next to its code."
          monospace
          value={address}
          onChange={(event) => setAddress(event.target.value)}
        />
        {picks.length > 0 ? (
          <div className="pairing-picks" role="group" aria-label="Found on this network">
            <span className="muted">Found on this network:</span>
            {picks.map((device) => (
              <Button key={device.id} onClick={() => setAddress(device.address)}>
                {device.name}
              </Button>
            ))}
          </div>
        ) : null}
        <TextField
          label="Code"
          hint="6 digits"
          monospace
          inputMode="numeric"
          autoComplete="off"
          value={code}
          onChange={(event) => setCode(event.target.value)}
        />
        <Button type="submit" variant="primary" disabled={!address.trim() || !code.trim()}>
          Pair
        </Button>
      </form>
    </Card>
  )
}

function ThisDeviceAddresses(): React.JSX.Element | null {
  const [device, setDevice] = useState<ThisDevice | null>(null)
  useEffect(() => {
    void window.edgecross.getThisDevice().then(setDevice)
  }, [])
  if (!device) return null
  return (
    <>
      <p className="muted">
        On the other computer, open EdgeCross, choose Pairing, and enter this code with one of these addresses:
      </p>
      <ul className="pairing-addresses">
        {device.addresses.map((address) => (
          <li key={address}>{address}</li>
        ))}
        <li>{device.name}</li>
      </ul>
    </>
  )
}
