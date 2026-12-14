import { useState } from 'react'
import type { EngineSnapshot } from '@shared/engine-status'
import { EngineBadge } from './components/EngineBadge'
import { Icon } from './components/Icon'
import { useEngineSnapshot, useTheme, type Theme } from './hooks'
import { DevicesScreen } from './screens/DevicesScreen'
import { LayoutScreen } from './screens/LayoutScreen'
import { SettingsScreen } from './screens/SettingsScreen'
import { TitleBar } from './TitleBar'

const screenTitles = { devices: 'Devices', layout: 'Layout', settings: 'Settings' }
type ScreenId = keyof typeof screenTitles
const screenIds = Object.keys(screenTitles) as ScreenId[]

interface ScreenProps {
  id: ScreenId
  snapshot: EngineSnapshot | null
  theme: Theme | null
}

function Screen({ id, snapshot, theme }: ScreenProps): React.JSX.Element | null {
  switch (id) {
    case 'devices':
      return snapshot && <DevicesScreen snapshot={snapshot} />
    case 'layout':
      return <LayoutScreen />
    case 'settings':
      return theme && <SettingsScreen theme={theme} />
  }
}

export default function App(): React.JSX.Element {
  const [current, setCurrent] = useState<ScreenId>('devices')
  const snapshot = useEngineSnapshot()
  const theme = useTheme()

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
                aria-current={id === current ? 'page' : undefined}
                onClick={() => setCurrent(id)}
              >
                <Icon name={id} />
                {screenTitles[id]}
              </button>
            ))}
          </nav>
          <div role="status">{snapshot ? <EngineBadge status={snapshot.status} /> : null}</div>
        </div>
        <main className="panel">
          <div className="screen" key={current}>
            <h1>{screenTitles[current]}</h1>
            <Screen id={current} snapshot={snapshot} theme={theme} />
          </div>
        </main>
      </div>
    </div>
  )
}
