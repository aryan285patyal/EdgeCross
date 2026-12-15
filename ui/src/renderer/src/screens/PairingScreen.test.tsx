// @vitest-environment jsdom
import { act, cleanup, render, screen } from '@testing-library/react'
import userEvent from '@testing-library/user-event'
import type { EngineAnswer, EngineSnapshot, NearbyAnswer, PairingInfo } from '@shared/engine-status'
import { afterEach, describe, expect, it, vi } from 'vitest'
import { PairingScreen } from './PairingScreen'

const endpoint = '/run/user/1000/edgecross/engine.sock'

function snapshot(pairing?: PairingInfo): EngineSnapshot {
  return { endpoint, status: { state: 'connected', version: '1.2.3', setUp: false, pairing, devices: [] } }
}

function fakeApi(answer: EngineAnswer = {}, nearby: NearbyAnswer = { devices: [] }) {
  return {
    nearbyDevices: vi.fn(async () => nearby),
    showPairingCode: vi.fn(async () => answer),
    enterPairingCode: vi.fn(async (_address: string, _code: string) => answer),
    cancelPairing: vi.fn(async () => answer),
    getThisDevice: vi.fn(async () => ({ name: 'desk', addresses: ['192.168.1.20', '10.0.0.5'] }))
  }
}

let api: ReturnType<typeof fakeApi>

async function open(shown: EngineSnapshot, answer?: EngineAnswer, nearby?: NearbyAnswer, address?: string) {
  api = fakeApi(answer, nearby)
  window.edgecross = api as never
  await act(async () => render(<PairingScreen snapshot={shown} address={address} />))
}

afterEach(cleanup)

describe('pairing screen', () => {
  it('offers to show a code or to enter one', async () => {
    await open(snapshot({ state: 'idle' }))
    await userEvent.click(screen.getByRole('button', { name: 'Show a code' }))
    expect(api.showPairingCode).toHaveBeenCalled()
  })

  it('enters the code with the address', async () => {
    await open(snapshot({ state: 'idle' }))
    const pair = screen.getByRole('button', { name: 'Pair' })
    expect((pair as HTMLButtonElement).disabled).toBe(true)
    await userEvent.type(screen.getByLabelText('Address of the other computer'), ' ubuntu.local ')
    await userEvent.type(screen.getByLabelText('Code'), '123 456{Enter}')
    expect(api.enterPairingCode).toHaveBeenCalledWith('ubuntu.local', '123 456')
  })

  it('says what the engine refused', async () => {
    await open(snapshot({ state: 'idle' }), { error: 'The code has 6 digits.' })
    await userEvent.type(screen.getByLabelText('Address of the other computer'), 'pc')
    await userEvent.type(screen.getByLabelText('Code'), '12{Enter}')
    expect((await screen.findByRole('alert')).textContent).toBe('The code has 6 digits.')
  })

  it('shows the code with the addresses to enter it with', async () => {
    await open(snapshot({ state: 'showing', code: '123 456' }))
    expect(screen.getByText('123 456')).toBeTruthy()
    expect(await screen.findByText('192.168.1.20')).toBeTruthy()
    expect(screen.getByText('desk')).toBeTruthy()
    await userEvent.click(screen.getByRole('button', { name: 'Cancel' }))
    expect(api.cancelPairing).toHaveBeenCalled()
  })

  it('explains why the code changed', async () => {
    await open(snapshot({ state: 'showing', code: '654 321', message: 'The code entered on Beta was wrong.' }))
    expect(screen.getByRole('alert').textContent).toBe('The code entered on Beta was wrong.')
  })

  it('says with which computer it paired', async () => {
    await open(snapshot({ state: 'paired', device: 'Ubuntu' }))
    expect(screen.getByRole('heading', { name: 'Paired with Ubuntu' })).toBeTruthy()
    await userEvent.click(screen.getByRole('button', { name: 'Done' }))
    expect(api.cancelPairing).toHaveBeenCalled()
  })

  it('says why pairing failed and offers to try again', async () => {
    await open(snapshot({ state: 'failed', message: 'The code does not match.' }))
    expect(screen.getByRole('alert').textContent).toBe('The code does not match.')
    await userEvent.click(screen.getByRole('button', { name: 'Try again' }))
    expect(api.cancelPairing).toHaveBeenCalled()
  })

  it('needs an engine that can pair', async () => {
    await open(snapshot())
    expect(screen.getByText(/cannot pair computers/)).toBeTruthy()
    await open({ endpoint, status: { state: 'not-running', reason: 'gone' } })
    expect(screen.getByText(/needs the engine/)).toBeTruthy()
  })

  it('starts with the address of a computer picked on the Devices screen', async () => {
    await open(snapshot({ state: 'idle' }), {}, undefined, '192.168.1.30:24850')
    const field = screen.getByLabelText(/Address of the other computer/) as HTMLInputElement
    expect(field.value).toBe('192.168.1.30:24850')
  })

  it('fills in the address of a computer found on the network', async () => {
    const found = { ip: '192.168.1.30', compatible: true, appVersion: '0.3.0' }
    await open(snapshot({ state: 'idle' }), {}, {
      devices: [
        { ...found, id: 'u1', name: 'Ubuntu', address: '192.168.1.30:24850', paired: false },
        { ...found, id: 'p1', name: 'Paired PC', address: '192.168.1.31:24850', paired: true }
      ]
    })
    const picks = await screen.findByRole('group', { name: 'Found on this network' })
    expect(picks.textContent).not.toContain('Paired PC')
    await userEvent.click(screen.getByRole('button', { name: 'Ubuntu' }))
    await userEvent.type(screen.getByLabelText(/Code/), '123456')
    await userEvent.click(screen.getByRole('button', { name: 'Pair' }))
    expect(api.enterPairingCode).toHaveBeenCalledWith('192.168.1.30:24850', '123456')
  })
})
