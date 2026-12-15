// @vitest-environment jsdom
import { act, cleanup, render, screen } from '@testing-library/react'
import userEvent from '@testing-library/user-event'
import type { EngineSnapshot, NearbyAnswer } from '@shared/engine-status'
import { afterEach, describe, expect, it, vi } from 'vitest'
import { SetupScreen } from './SetupScreen'
import { setupSteps } from './steps'

const endpoint = '/run/user/1000/edgecross/engine.sock'
const waiting: EngineSnapshot = {
  endpoint,
  status: { state: 'connected', version: '0.1.0', setUp: false, pairing: { state: 'idle' }, devices: [] }
}
const paired: EngineSnapshot = {
  endpoint,
  status: {
    state: 'connected',
    version: '0.1.0',
    setUp: true,
    pairing: { state: 'paired', device: 'Ubuntu' },
    devices: [{ id: 'a1b2', name: 'Ubuntu' }]
  }
}

let onFinish: ReturnType<typeof vi.fn<(screen: 'layout' | 'devices') => void>>
let nearbyDevices: ReturnType<typeof vi.fn<() => Promise<NearbyAnswer>>>
let fixProblem: ReturnType<typeof vi.fn<() => Promise<void>>>
let setSettings: ReturnType<typeof vi.fn<(changes: object) => Promise<object>>>

async function open(platform: string, snapshot: EngineSnapshot = waiting) {
  onFinish = vi.fn()
  nearbyDevices = vi.fn(async () => ({ devices: [] }))
  fixProblem = vi.fn(async () => {})
  setSettings = vi.fn(async (_changes: object) => ({}))
  window.edgecross = {
    setSettings,
    nearbyDevices,
    fixProblem,
    getThisDevice: async () => ({ name: 'desk', addresses: [] }),
    showPairingCode: async () => ({}),
    enterPairingCode: async () => ({}),
    cancelPairing: async () => ({})
  } as never
  const view = await act(async () =>
    render(<SetupScreen snapshot={snapshot} platform={platform} onFinish={onFinish} />)
  )
  return (next: EngineSnapshot) =>
    act(() => view.rerender(<SetupScreen snapshot={next} platform={platform} onFinish={onFinish} />))
}

const heading = () => screen.getByRole('heading', { level: 1 }).textContent
const click = (name: string) => userEvent.click(screen.getByRole('button', { name }))

afterEach(cleanup)

describe('setup steps', () => {
  it('asks Windows about the firewall before pairing, and explains GNOME before pairing on Ubuntu', () => {
    expect(setupSteps('win32')).toEqual(['welcome', 'network', 'pair', 'done'])
    expect(setupSteps('linux')).toEqual(['welcome', 'share', 'pair', 'done'])
    expect(setupSteps('darwin')).toEqual(['welcome', 'pair', 'done'])
  })
})

describe('setup on Windows', () => {
  it('explains the firewall prompt before it makes Windows ask', async () => {
    await open('win32')
    await click('Start')
    expect(heading()).toBe('Let Windows find Ubuntu')
    expect(screen.getByText(/Windows asks once whether to allow that/)).toBeTruthy()
    expect(nearbyDevices).not.toHaveBeenCalled()
    expect((screen.getByRole('button', { name: 'Next' }) as HTMLButtonElement).disabled).toBe(true)
    await click('Ask Windows now')
    expect(nearbyDevices).toHaveBeenCalledOnce()
    expect(screen.getByText('No other computer found yet')).toBeTruthy()
    expect(screen.getByText(/Allow an app through firewall/)).toBeTruthy()
  })

  it('asks again after a denied prompt and shows what it found', async () => {
    await open('win32')
    await click('Start')
    await click('Ask Windows now')
    nearbyDevices.mockResolvedValueOnce({
      devices: [{ id: 'x', name: 'Ubuntu', ip: '192.168.1.30', paired: false, compatible: true, appVersion: '0.1.0' }]
    })
    await click('Ask again')
    expect(screen.getByText('Found Ubuntu')).toBeTruthy()
    await click('Next')
    expect(heading()).toBe('Pair with the other computer')
  })

  it('pairs, then ends on the Layout screen', async () => {
    const becomes = await open('win32')
    await click('Start')
    await click('Ask Windows now')
    await click('Next')
    expect(screen.getByRole('button', { name: 'Skip for now' })).toBeTruthy()
    await becomes(paired)
    expect(screen.queryByRole('button', { name: 'Skip for now' })).toBeNull()
    await click('Next')
    expect(heading()).toBe('Ready')
    expect(screen.getByText('EdgeCross is set up')).toBeTruthy()
    await click('Arrange the monitors')
    expect(setSettings).toHaveBeenCalledWith({ autostart: true })
    expect(onFinish).toHaveBeenCalledWith('layout')
  })

  it('leaves the autostart off when the user says so', async () => {
    const becomes = await open('win32')
    await click('Start')
    await click('Ask Windows now')
    await click('Next')
    await becomes(paired)
    await click('Next')
    await userEvent.click(screen.getByRole('checkbox', { name: 'Start EdgeCross when I sign in' }))
    await click('Close')
    expect(setSettings).toHaveBeenCalledWith({ autostart: false })
    expect(onFinish).toHaveBeenCalledWith('devices')
  })
})

describe('setup on Ubuntu', () => {
  it('explains the GNOME dialog, and offers to ask again when it was declined', async () => {
    const becomes = await open('linux')
    await click('Start')
    expect(heading()).toBe('Let Windows control this computer')
    expect(screen.getByText(/Choose/).textContent).toMatch(/Share/)
    await click('Got it')
    await becomes(paired)
    await click('Next')
    await becomes({
      endpoint,
      status: {
        ...(paired.status as object),
        problem: {
          kind: 'remote-control-denied',
          device: 'this',
          title: 'Remote control was not allowed',
          details: 'Choose Share in the dialog.',
          fix: { label: 'Try again', action: 'try-again' }
        }
      } as EngineSnapshot['status']
    })
    expect(screen.getByRole('alert').textContent).toMatch(/^Remote control was not allowed/)
    await click('Try again')
    expect(fixProblem).toHaveBeenCalledOnce()
  })

  it('goes back a step', async () => {
    await open('linux')
    await click('Start')
    await click('Got it')
    await click('Back')
    expect(heading()).toBe('Let Windows control this computer')
  })
})

describe('skipping', () => {
  it('can be skipped from the start', async () => {
    await open('linux')
    await click('Skip the setup')
    expect(onFinish).toHaveBeenCalledWith('devices')
  })
})
