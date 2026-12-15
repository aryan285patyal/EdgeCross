// @vitest-environment jsdom
import { act, cleanup, render, screen } from '@testing-library/react'
import userEvent from '@testing-library/user-event'
import type { EngineSnapshot, Problem } from '@shared/engine-status'
import { afterEach, describe, expect, it, vi } from 'vitest'
import { ProblemWindow } from './ProblemWindow'

const endpoint = '/run/user/1000/edgecross/engine.sock'
const denied: Problem = {
  kind: 'remote-control-denied',
  device: 'other',
  title: 'Ubuntu did not allow remote control',
  details: 'Click Fix it, then choose "Share" on Ubuntu.',
  fix: { label: 'Ask Ubuntu again', action: 'ask-other-device' }
}

function withProblem(problem: Problem | null): EngineSnapshot {
  return {
    endpoint,
    status: { state: 'connected', version: '1.2.3', link: { phase: 'connected', peer: 'Ubuntu' }, problem }
  }
}

function fakeApi(snapshot: EngineSnapshot, fixProblem = vi.fn(async () => {})) {
  let onSnapshot = (_: EngineSnapshot): void => {}
  return {
    api: {
      getEngineSnapshot: vi.fn(async () => snapshot),
      onEngineSnapshot: vi.fn((listener: typeof onSnapshot) => {
        onSnapshot = listener
        return () => {}
      }),
      fixProblem,
      openMainWindow: vi.fn(),
      closeWindow: vi.fn()
    },
    engineBecomes: (next: EngineSnapshot) => act(() => onSnapshot(next))
  }
}

let fake: ReturnType<typeof fakeApi>

async function open(snapshot: EngineSnapshot, fixProblem?: ReturnType<typeof vi.fn>) {
  fake = fakeApi(snapshot, fixProblem as never)
  window.edgecross = fake.api as never
  await act(async () => render(<ProblemWindow />))
}

afterEach(cleanup)

describe('the problem window', () => {
  it('says what happened, and where', async () => {
    await open(withProblem(denied))
    expect(screen.getByRole('heading', { level: 1 }).textContent).toBe(denied.title)
    expect(screen.getByText(denied.details)).toBeTruthy()
    expect(screen.getByText('On Ubuntu')).toBeTruthy()
  })

  it('runs the fix', async () => {
    await open(withProblem(denied))
    await userEvent.click(screen.getByRole('button', { name: 'Ask Ubuntu again' }))
    expect(fake.api.fixProblem).toHaveBeenCalledTimes(1)
  })

  it('says when the fix did not work', async () => {
    await open(
      withProblem(denied),
      vi.fn(async () => {
        throw new Error('the engine did not answer')
      })
    )
    await userEvent.click(screen.getByRole('button', { name: 'Ask Ubuntu again' }))
    expect(screen.getByText('That did not work: the engine did not answer')).toBeTruthy()
    expect((screen.getByRole('button', { name: 'Ask Ubuntu again' }) as HTMLButtonElement).disabled).toBe(false)
  })

  it('says when the problem is over', async () => {
    await open(withProblem(denied))
    await fake.engineBecomes(withProblem(null))
    expect(screen.getByRole('heading', { level: 1 }).textContent).toBe('Everything works again')
    await userEvent.click(screen.getByRole('button', { name: 'Open settings' }))
    expect(fake.api.openMainWindow).toHaveBeenCalled()
  })

  it('names a problem on this PC', async () => {
    await open(withProblem({ ...denied, device: 'this', title: 'Remote control was not allowed' }))
    expect(screen.getByText('On this PC')).toBeTruthy()
  })

  it('says when the engine is not running', async () => {
    await open({ endpoint, status: { state: 'not-running', reason: 'gone' } })
    expect(screen.getByRole('heading', { level: 1 }).textContent).toBe('EdgeCross is not running')
    await userEvent.click(screen.getByRole('button', { name: 'Close' }))
    expect(fake.api.closeWindow).toHaveBeenCalled()
  })
})
