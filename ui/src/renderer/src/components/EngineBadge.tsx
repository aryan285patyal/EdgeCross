import type { EngineStatus } from '@shared/engine-status'
import { StatusBadge } from './StatusBadge'

export function EngineBadge({ status }: { status: EngineStatus }): React.JSX.Element {
  switch (status.state) {
    case 'connected':
      return <StatusBadge tone="ok">Engine connected</StatusBadge>
    case 'connecting':
      return <StatusBadge tone="wait">Connecting to engine…</StatusBadge>
    case 'not-running':
      return <StatusBadge tone="bad">Engine not running</StatusBadge>
  }
}
