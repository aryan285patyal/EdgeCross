// @vitest-environment jsdom
import { act, cleanup, render, screen, within } from '@testing-library/react'
import userEvent from '@testing-library/user-event'
import type { EngineAnswer, EngineSnapshot, NearbyAnswer, NearbyDevice, PairedDevice } from '@shared/engine-status'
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

const nearbyUbuntu: NearbyDevice = {
  id: 'n1',
  name: 'Ubuntu',
  ip: '192.168.1.30',
  address: '192.168.1.30:24850',
  paired: false,
  compatible: true,
  appVersion: '0.3.0'
}

let removeDevice: ReturnType<typeof vi.fn<(id: string) => Promise<EngineAnswer>>>
let onPair: ReturnType<typeof vi.fn<(address: string) => void>>

async function open(
  shown: EngineSnapshot,
  answer: EngineAnswer = {},
  nearby: NearbyAnswer = { devices: [] },
  platform = 'linux'
) {
  removeDevice = vi.fn(async (_id: string) => answer)
  onPair = vi.fn<(address: string) => void>()
  window.edgecross = { removeDevice, nearbyDevices: vi.fn(async () => nearby), platform } as never
  await act(async () => render(<div id="workspace"><DevicesScreen snapshot={shown} onPair={onPair} /></div>))
}

afterEach(cleanup)

describe('devices screen', () => {
  it('pairs a computer by its address', async () => {
    await open(snapshot([]))
    await userEvent.click(screen.getByRole('button', { name: 'Add by address' }))
    expect(onPair).toHaveBeenCalledWith('')
  })

  it('pairs a computer found on the network', async () => {
    await open(snapshot([]), {}, { devices: [nearbyUbuntu] })
    const found = within(await screen.findByRole('list', { name: 'Computers on this network' }))
    expect(found.getByText('192.168.1.30')).toBeTruthy()
    await userEvent.click(found.getByRole('button', { name: 'Pair' }))
    expect(onPair).toHaveBeenCalledWith('192.168.1.30:24850')
  })

  it('lists only computers that are not paired yet as found', async () => {
    await open(snapshot([ubuntu]), {}, { devices: [{ ...nearbyUbuntu, paired: true }] })
    expect(await screen.findByText(/No other computer with EdgeCross yet/)).toBeTruthy()
  })

  it('says when a found computer runs a version that does not work with this one', async () => {
    await open(snapshot([]), {}, { devices: [{ ...nearbyUbuntu, compatible: false, appVersion: '0.1.0' }] })
    expect(await screen.findByText('EdgeCross 0.1.0 does not work with this one')).toBeTruthy()
  })

  it('says why it cannot look for computers', async () => {
    await open(snapshot([]), {}, { devices: [], error: 'Cannot look for other devices: no network.' })
    expect((await screen.findByRole('alert')).textContent).toBe('Cannot look for other devices: no network.')
  })

  it('explains the Windows firewall question on Windows only', async () => {
    await open(snapshot([]), {}, { devices: [] }, 'win32')
    expect(screen.getByText(/Windows asks whether EdgeCross may use the network/)).toBeTruthy()
    cleanup()
    await open(snapshot([]))
    expect(screen.queryByText(/Windows asks whether EdgeCross may use the network/)).toBeNull()
  })

  it('shows the latency of the connected computer', async () => {
    const laptop: PairedDevice = { id: 'c3', name: 'Laptop', connected: false, latencyMs: null }
    await open(snapshot([{ ...ubuntu, connected: true, latencyMs: 2.34 }, laptop]))
    const list = within(screen.getAllByRole('list')[0] as HTMLElement)
    expect(list.getByText('Connected · 2.3 ms')).toBeTruthy()
    expect(list.getByText('Not connected')).toBeTruthy()
  })

  it('lists the paired computers and which one is connected', async () => {
    await open(snapshot([ubuntu, { id: 'c3', name: 'Laptop' }], 'Ubuntu'))
    const paired = within(screen.getAllByRole('list')[0] as HTMLElement)
    const [first, second, ...rest] = paired.getAllByRole('listitem')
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
