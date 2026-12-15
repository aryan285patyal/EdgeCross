import { useState } from 'react'
import type { EngineSnapshot, NearbyAnswer } from '@shared/engine-status'
import { Button } from '../components/Button'
import { Card } from '../components/Card'
import { StatusBadge } from '../components/StatusBadge'
import { PairingScreen } from '../screens/PairingScreen'
import { setupSteps, type SetupStep } from './steps'
import './SetupScreen.css'

interface SetupScreenProps {
  snapshot: EngineSnapshot | null
  platform: string
  /** Ends the setup and shows that screen. */
  onFinish: (screen: 'layout' | 'devices') => void
}

const stepTitles: Record<SetupStep, string> = {
  welcome: 'Welcome to EdgeCross',
  network: 'Let Windows find Ubuntu',
  share: 'Let Windows control this computer',
  pair: 'Pair with the other computer',
  done: 'Ready'
}

/** Walks through the system prompts and pairing, the first time EdgeCross opens. */
export function SetupScreen({ snapshot, platform, onFinish }: SetupScreenProps): React.JSX.Element {
  const steps = setupSteps(platform)
  const [index, setIndex] = useState(0)
  const step = steps[index] ?? 'done'
  const next = (): void => setIndex((current) => Math.min(current + 1, steps.length - 1))
  const back = index > 0 && step !== 'done' ? () => setIndex(index - 1) : undefined
  return (
    <div className="setup">
      <ol className="setup-progress" aria-label="Setup steps">
        {steps.map((id, position) => (
          <li key={id} aria-current={position === index ? 'step' : undefined} data-done={position < index}>
            {stepTitles[id]}
          </li>
        ))}
      </ol>
      <h1>{stepTitles[step]}</h1>
      {step === 'welcome' ? <Welcome platform={platform} next={next} skip={() => onFinish('devices')} /> : null}
      {step === 'network' ? <Network next={next} back={back} /> : null}
      {step === 'share' ? <Share next={next} back={back} /> : null}
      {step === 'pair' ? <Pair snapshot={snapshot} next={next} back={back} /> : null}
      {step === 'done' ? <Done snapshot={snapshot} platform={platform} onFinish={onFinish} /> : null}
    </div>
  )
}

function Actions({ children, back }: { children: React.ReactNode; back?: () => void }): React.JSX.Element {
  return (
    <div className="setup-actions">
      {back ? <Button onClick={back}>Back</Button> : null}
      {children}
    </div>
  )
}

interface WelcomeProps {
  platform: string
  next: () => void
  skip: () => void
}

function Welcome({ platform, next, skip }: WelcomeProps): React.JSX.Element {
  const roles: Record<string, string> = {
    win32:
      'The keyboard and mouse of this PC will also control your Ubuntu PC: ' +
      'move the pointer over the edge of the screen and it carries on there.',
    linux:
      'Your Windows PC’s keyboard and mouse will also control this computer: ' +
      'move the pointer over the edge of the Windows screen and it carries on here.'
  }
  const role = roles[platform] ?? 'EdgeCross shares one keyboard and mouse between a Windows PC and an Ubuntu PC.'
  return (
    <Card title="One keyboard and mouse for two computers">
      <p>{role}</p>
      <p className="muted">
        This takes about two minutes. Install EdgeCross on the other computer too and open it there; both walk through
        the same steps.
      </p>
      <Actions>
        <Button variant="primary" onClick={next}>
          Start
        </Button>
        <Button onClick={skip}>Skip the setup</Button>
      </Actions>
    </Card>
  )
}

/** Windows: looking for computers on the network makes Windows Firewall ask about EdgeCross. */
function Network({ next, back }: { next: () => void; back?: () => void }): React.JSX.Element {
  const [asked, setAsked] = useState<NearbyAnswer | null>(null)
  const [asking, setAsking] = useState(false)
  const ask = async (): Promise<void> => {
    setAsking(true)
    try {
      setAsked(await window.edgecross.nearbyDevices())
    } finally {
      setAsking(false)
    }
  }
  const found = asked?.devices.filter((device) => !device.paired) ?? []
  return (
    <Card title="Windows Firewall will ask">
      <p>
        To find Ubuntu and reach it, EdgeCross uses your local network. Windows asks once whether to allow that. When
        it asks, tick <strong>Private networks</strong> and choose <strong>Allow</strong>.
      </p>
      <p className="muted">
        EdgeCross only talks to your own computers on this network. It sends nothing anywhere else.
      </p>
      {asked?.error ? (
        <div role="alert">
          <StatusBadge tone="bad">{asked.error}</StatusBadge>
        </div>
      ) : null}
      {asked && !asked.error ? (
        <div className="setup-result" role="status">
          {found.length > 0 ? (
            <StatusBadge tone="ok">{`Found ${found.map((device) => device.name).join(', ')}`}</StatusBadge>
          ) : (
            <StatusBadge tone="neutral">No other computer found yet</StatusBadge>
          )}
          <p className="muted">
            If you chose Cancel, or Ubuntu is open but not found: open Windows Security, then Firewall &amp; network
            protection, then Allow an app through firewall, and tick Private for EdgeCross. Then ask again.
          </p>
        </div>
      ) : null}
      <Actions back={back}>
        <Button variant={asked ? 'secondary' : 'primary'} onClick={() => void ask()} disabled={asking}>
          {asking ? 'Asking…' : asked ? 'Ask again' : 'Ask Windows now'}
        </Button>
        <Button variant={asked ? 'primary' : 'secondary'} onClick={next} disabled={!asked}>
          Next
        </Button>
      </Actions>
    </Card>
  )
}

/** Ubuntu: GNOME asks to allow remote control as soon as a computer is paired. */
function Share({ next, back }: { next: () => void; back?: () => void }): React.JSX.Element {
  return (
    <Card title="GNOME will ask">
      <p>
        Right after pairing, Ubuntu shows a dialog asking whether to allow remote control of this computer. Choose{' '}
        <strong>Share</strong>, and if it offers to remember the choice, turn that on, so it does not ask again after
        every login.
      </p>
      <p className="muted">
        Without it, Windows can connect but cannot move the pointer or type here. You can allow it later from the
        problem notification.
      </p>
      <Actions back={back}>
        <Button variant="primary" onClick={next}>
          Got it
        </Button>
      </Actions>
    </Card>
  )
}

function pairedNames(snapshot: EngineSnapshot | null): string[] {
  const status = snapshot?.status
  if (status?.state !== 'connected') return []
  return (status.devices ?? []).map((device) => device.name)
}

interface PairProps {
  snapshot: EngineSnapshot | null
  next: () => void
  back?: () => void
}

function Pair({ snapshot, next, back }: PairProps): React.JSX.Element {
  const paired = pairedNames(snapshot)
  return (
    <>
      <p className="muted">
        One computer shows a 6-digit code and the other enters it. Either can show it; the other must be on the same
        network.
      </p>
      {snapshot ? <PairingScreen snapshot={snapshot} /> : null}
      <Actions back={back}>
        <Button variant={paired.length > 0 ? 'primary' : 'secondary'} onClick={next}>
          {paired.length > 0 ? 'Next' : 'Skip for now'}
        </Button>
      </Actions>
    </>
  )
}

/** Says what is left: a denied prompt shows its fix, such as asking GNOME again. */
function Done({ snapshot, platform, onFinish }: SetupScreenProps): React.JSX.Element {
  const status = snapshot?.status
  const problem = status?.state === 'connected' ? status.problem : null
  const paired = pairedNames(snapshot)
  const [retrying, setRetrying] = useState(false)
  const [startAtSignIn, setStartAtSignIn] = useState(true)
  // The engine starts whenever the user signs in, unless they said otherwise.
  const finish = async (screen: 'layout' | 'devices'): Promise<void> => {
    if (status?.state === 'connected') await window.edgecross.setSettings({ autostart: startAtSignIn })
    onFinish(screen)
  }
  const retry = async (): Promise<void> => {
    setRetrying(true)
    try {
      await window.edgecross.fixProblem()
    } finally {
      setRetrying(false)
    }
  }
  return (
    <Card title={paired.length > 0 ? 'EdgeCross is set up' : 'Almost done'}>
      {problem ? (
        <div className="setup-problem" role="alert">
          <StatusBadge tone="bad">{problem.title}</StatusBadge>
          <p>{problem.details}</p>
          <Button variant="primary" onClick={() => void retry()} disabled={retrying}>
            {problem.fix.label}
          </Button>
        </div>
      ) : null}
      {paired.length > 0 ? (
        <p>
          Next, arrange the monitors of both computers as they stand on your desk, so the pointer crosses at the
          right edge.{platform === 'linux' ? ' You can also do that on Windows.' : ''}
        </p>
      ) : (
        <p>Pair with the other computer on the Pairing screen when it is ready. Then arrange the monitors.</p>
      )}
      <label className="setup-check">
        <input type="checkbox" checked={startAtSignIn} onChange={(event) => setStartAtSignIn(event.target.checked)} />
        <span>Start EdgeCross when I sign in</span>
      </label>
      <p className="muted">You can change this and run the setup again in Settings.</p>
      <Actions>
        <Button variant="primary" onClick={() => void finish('layout')}>
          Arrange the monitors
        </Button>
        <Button onClick={() => void finish('devices')}>Close</Button>
      </Actions>
    </Card>
  )
}
