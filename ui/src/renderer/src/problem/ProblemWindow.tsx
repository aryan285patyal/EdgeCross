import { useState } from 'react'
import type { EngineStatus, Problem } from '@shared/engine-status'
import { Button } from '../components/Button'
import { Icon } from '../components/Icon'
import { StatusBadge } from '../components/StatusBadge'
import { TouchingScreens } from '../components/TouchingScreens'
import { useEngineSnapshot } from '../hooks'
import './ProblemWindow.css'

/** Where the problem is, in words. */
function where(problem: Problem, status: EngineStatus): string {
  if (problem.device === 'this') return 'On this PC'
  const peer = status.state === 'connected' ? status.link?.peer : undefined
  return peer ? `On ${peer}` : 'On the other PC'
}

interface ContentProps {
  status: EngineStatus
}

function Content({ status }: ContentProps): React.JSX.Element {
  const [fixing, setFixing] = useState(false)
  const [failure, setFailure] = useState<string | null>(null)
  const { closeWindow, openMainWindow, fixProblem } = window.edgecross

  const fix = (): void => {
    setFixing(true)
    setFailure(null)
    fixProblem().then(
      () => setFixing(false),
      (error: unknown) => {
        setFixing(false)
        setFailure(error instanceof Error ? error.message : String(error))
      }
    )
  }

  if (status.state !== 'connected') {
    return (
      <>
        <StatusBadge tone={status.state === 'connecting' ? 'wait' : 'bad'}>
          {status.state === 'connecting' ? 'Connecting to engine…' : 'Engine not running'}
        </StatusBadge>
        <h1>EdgeCross is not running</h1>
        <p>Start EdgeCross again from the app menu, or sign out and in again if it starts with your login.</p>
        <footer>
          <Button onClick={() => closeWindow()}>Close</Button>
        </footer>
      </>
    )
  }

  const problem = status.problem
  if (!problem) {
    return (
      <>
        <StatusBadge tone="ok">Solved</StatusBadge>
        <h1>Everything works again</h1>
        <p>The problem is over. Nothing more to do.</p>
        <footer>
          <Button onClick={() => openMainWindow()}>Open settings</Button>
          <Button variant="primary" onClick={() => closeWindow()}>
            Close
          </Button>
        </footer>
      </>
    )
  }

  return (
    <>
      <StatusBadge tone="bad">{where(problem, status)}</StatusBadge>
      <h1>{problem.title}</h1>
      <p>{problem.details}</p>
      {failure ? <p className="problem-failure">That did not work: {failure}</p> : null}
      <footer>
        <Button onClick={() => closeWindow()}>Close</Button>
        <Button variant="primary" disabled={fixing} onClick={fix}>
          {problem.fix.label}
        </Button>
      </footer>
    </>
  )
}

/**
 * A small window for one problem: what happened, and a button that fixes it
 * (docs/problems.md). It follows the engine, so it says when the problem is over.
 */
export function ProblemWindow(): React.JSX.Element {
  const snapshot = useEngineSnapshot()
  return (
    <div className="problem-window">
      <header className="title-bar">
        <TouchingScreens width={30} />
        EdgeCross
        <div className="window-controls">
          <button type="button" aria-label="Close window" onClick={() => window.edgecross.closeWindow()}>
            <Icon name="close" />
          </button>
        </div>
      </header>
      <main className="problem" aria-live="polite">
        {snapshot ? <Content status={snapshot.status} /> : null}
      </main>
    </div>
  )
}
