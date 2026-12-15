import { useEffect, useState } from 'react'
import type { EngineSnapshot } from '@shared/engine-status'
import { EngineBadge } from './components/EngineBadge'
import { Icon } from './components/Icon'
import { useEngineSnapshot, useSetup, useTheme, type Theme } from './hooks'
import { DevicesScreen } from './screens/DevicesScreen'
import { LayoutScreen } from './screens/LayoutScreen'
import { PairingScreen } from './screens/PairingScreen'
import { SettingsScreen } from './screens/SettingsScreen'
import { SetupScreen } from './setup/SetupScreen'
import { TitleBar } from './TitleBar'

const screenTitles = { devices: 'Devices', pairing: 'Pairing', layout: 'Layout', settings: 'Settings' }
type ScreenId = keyof typeof screenTitles
const screenIds = Object.keys(screenTitles) as ScreenId[]

function isScreenId(value: string): value is ScreenId {
  return (screenIds as string[]).includes(value)
}

interface ScreenProps {
  id: ScreenId
  snapshot: EngineSnapshot | null
  theme: Theme | null
  /** Where "Pair" on the Devices screen asked to pair with, if anywhere. */
  pairingAddress: string
  showPairing: (address: string) => void
  runSetup: () => void
}

function Screen({ id, snapshot, theme, pairingAddress, showPairing, runSetup }: ScreenProps): React.JSX.Element | null {
  switch (id) {
    case 'devices':
      return snapshot && <DevicesScreen snapshot={snapshot} onPair={showPairing} />
    case 'pairing':
      return snapshot && <PairingScreen snapshot={snapshot} address={pairingAddress} />
    case 'layout':
      return <LayoutScreen />
    case 'settings':
      return theme && <SettingsScreen theme={theme} onRunSetup={runSetup} />
  }
}

export default function App(): React.JSX.Element {
  const [current, setCurrent] = useState<ScreenId>('devices')
  const [pairingAddress, setPairingAddress] = useState('')
  const show = (id: ScreenId): void => {
    setPairingAddress('')
    setCurrent(id)
  }
  const showPairing = (address: string): void => {
    setPairingAddress(address)
    setCurrent('pairing')
  }
  const snapshot = useEngineSnapshot()
  const theme = useTheme()
  const setup = useSetup(snapshot)
  // "Pair again" in the problem window opens the pairing screen.
  useEffect(
    () =>
      window.edgecross.onShowScreen((screen) => {
        if (isScreenId(screen)) {
          setPairingAddress('')
          setCurrent(screen)
        }
      }),
    []
  )

  return (
    <div className="frame">
      <TitleBar />
      <div className="workspace" id="workspace">
        <div className="side">
          <nav>
            {screenIds.map((id) => (
              <button
                key={id}
                type="button"
                aria-current={!setup.shown && id === current ? 'page' : undefined}
                onClick={() => {
                  setup.leave()
                  show(id)
                }}
              >
                <Icon name={id} />
                {screenTitles[id]}
              </button>
            ))}
          </nav>
          <div role="status">{snapshot ? <EngineBadge status={snapshot.status} /> : null}</div>
        </div>
        <main className="panel">
          {setup.shown ? (
            <div className="screen" key="setup">
              <SetupScreen
                snapshot={snapshot}
                platform={window.edgecross.platform}
                onFinish={(screen) => {
                  setup.finish()
                  show(screen)
                }}
              />
            </div>
          ) : (
            <div className="screen" key={current}>
              <h1>{screenTitles[current]}</h1>
              <Screen
                id={current}
                snapshot={snapshot}
                theme={theme}
                pairingAddress={pairingAddress}
                showPairing={showPairing}
                runSetup={setup.run}
              />
            </div>
          )}
        </main>
      </div>
    </div>
  )
}
