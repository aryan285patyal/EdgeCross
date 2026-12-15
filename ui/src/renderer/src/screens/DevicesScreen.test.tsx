// @vitest-environment jsdom
import { act, cleanup, render, screen, within } from '@testing-library/react'
import userEvent from '@testing-library/user-event'
import type { EngineAnswer, EngineSnapshot, PairedDevice } from '@shared/engine-status'
import { afterEach, describe, expect, it, vi } from 'vitest'
import { DevicesScreen } from './DevicesScreen'

const endpoint = '/run/user/1000/edgecross/engine.sock'
const ubuntu: PairedDevice = { id: 'a1b2', name: 'Ubuntu', address: '192.168.1.20:24850' }

function snapshot(devices?: PairedDevice[], peer?: string): EngineSnapshot {
  return {
    endpoint,
    status: {
      state: 'connected',
      version: '1.2.3',
      link: peer ? { phase: 'connected', peer } : { phase: 'disconnected' },
      devices
    }
  }
}

let removeDevice: ReturnType<typeof vi.fn<(id: string) => Promise<EngineAnswer>>>
let onPair: ReturnType<typeof vi.fn<() => void>>

async function open(shown: EngineSnapshot, answer: EngineAnswer = {}) {
  removeDevice = vi.fn(async (_id: string) => answer)
  onPair = vi.fn<() => void>()
  window.edgecross = { removeDevice } as never
  await act(async () => render(<div id="workspace"><DevicesScreen snapshot={shown} onPair={onPair} /></div>))
}

afterEach(cleanup)

describe('devices screen', () => {
  it('leads to pairing while nothing is paired', async () => {
    await open(snapshot([]))
    await userEvent.click(screen.getByRole('button', { name: 'Pair a computer' }))
    expect(onPair).toHaveBeenCalled()
  })

  it('lists the paired computers and which one is connected', async () => {
    await open(snapshot([ubuntu, { id: 'c3', name: 'Laptop' }], 'Ubuntu'))
    const [first, second, ...rest] = screen.getAllByRole('listitem')
    expect(rest).toHaveLength(0)
    expect(within(first as HTMLElement).getByText('Connected')).toBeTruthy()
    expect(within(first as HTMLElement).getByText('192.168.1.20:24850')).toBeTruthy()
    expect(within(second as HTMLElement).getByText('Not connected')).toBeTruthy()
  })

  it('removes a computer after asking', async () => {
    await open(snapshot([ubuntu]))
    await userEvent.click(screen.getByRole('button', { name: 'Remove' }))
    const dialog = within(screen.getByRole('dialog', { name: 'Remove Ubuntu?' }))
    await userEvent.click(dialog.getByRole('button', { name: 'Keep it' }))
    expect(removeDevice).not.toHaveBeenCalled()
    await userEvent.click(screen.getByRole('button', { name: 'Remove' }))
    await userEvent.click(within(screen.getByRole('dialog')).getByRole('button', { name: 'Remove' }))
    expect(removeDevice).toHaveBeenCalledWith('a1b2')
    expect(screen.queryByRole('dialog')).toBeNull()
  })

  it('keeps the question open when removing fails', async () => {
    await open(snapshot([ubuntu]), { error: 'cannot write paired.json' })
    await userEvent.click(screen.getByRole('button', { name: 'Remove' }))
    await userEvent.click(within(screen.getByRole('dialog')).getByRole('button', { name: 'Remove' }))
    expect((await screen.findByRole('alert')).textContent).toBe('cannot write paired.json')
  })
})
