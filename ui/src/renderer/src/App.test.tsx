// @vitest-environment jsdom
import { act, cleanup, render, screen, within } from '@testing-library/react'
import userEvent from '@testing-library/user-event'
import type { EngineSnapshot } from '@shared/engine-status'
import type { ThemeChoice } from '@shared/theme'
import { afterEach, describe, expect, it, vi } from 'vitest'
import App from './App'

const endpoint = '/run/user/1000/edgecross/engine.sock'
const connected: EngineSnapshot = { endpoint, status: { state: 'connected', version: '1.2.3' } }
const notRunning: EngineSnapshot = { endpoint, status: { state: 'not-running', reason: 'No such file' } }

// Stands in for what the preload script offers.
function fakeApi(snapshot: EngineSnapshot, theme: ThemeChoice, setupDone = true) {
  let onSnapshot = (_: EngineSnapshot): void => {}
  let onMaximized = (_: boolean): void => {}
  let onShowScreen = (_: string): void => {}
  return {
    api: {
      getEngineSnapshot: vi.fn(async () => snapshot),
      onEngineSnapshot: vi.fn((listener: typeof onSnapshot) => {
        onSnapshot = listener
        return () => {}
      }),
      getTheme: vi.fn(async () => theme),
      setTheme: vi.fn(async (_: ThemeChoice) => {}),
      minimizeWindow: vi.fn(),
      toggleMaximizeWindow: vi.fn(),
      closeWindow: vi.fn(),
      isWindowMaximized: vi.fn(async () => false),
      fixProblem: vi.fn(async () => {}),
      openMainWindow: vi.fn(),
      showPairingCode: vi.fn(async () => ({})),
      enterPairingCode: vi.fn(async (_address: string, _code: string) => ({})),
      cancelPairing: vi.fn(async () => ({})),
      removeDevice: vi.fn(async (_id: string) => ({})),
      getThisDevice: vi.fn(async () => ({ name: 'desk', addresses: ['192.168.1.20'] })),
      nearbyDevices: vi.fn(async () => ({ devices: [] })),
      getLayout: vi.fn(async () => ({ devices: [], placements: [], editedAt: null, editedBy: null })),
      setLayout: vi.fn(async () => ({})),
      getSettings: vi.fn(async () => ({
        controls: false,
        deadCorner: 0,
        lockKey: 'Scroll Lock',
        lockKeys: ['Scroll Lock', 'Pause', 'none'],
        devices: [],
        autostart: true,
        shareClipboard: true,
        limits: { deadCorner: 200, minSpeed: 0.25, maxSpeed: 4 },
        problem: null
      })),
      setSettings: vi.fn(async () => ({})),
      exportDiagnostics: vi.fn(async () => ({ canceled: true as const })),
      isSetupDone: vi.fn(async () => setupDone),
      setSetupDone: vi.fn(async (done: boolean) => {
        setupDone = done
      }),
      platform: 'linux',
      onShowScreen: vi.fn((listener: typeof onShowScreen) => {
        onShowScreen = listener
        return () => {}
      }),
      onWindowMaximized: vi.fn((listener: typeof onMaximized) => {
        onMaximized = listener
        return () => {}
      })
    },
    engineBecomes: (next: EngineSnapshot) => act(() => onSnapshot(next)),
    maximizedBecomes: (next: boolean) => act(() => onMaximized(next)),
    appShows: (screenName: string) => act(() => onShowScreen(screenName))
  }
}

let fake: ReturnType<typeof fakeApi>

async function open(snapshot = connected, theme: ThemeChoice = 'system', setupDone = true) {
  fake = fakeApi(snapshot, theme, setupDone)
  window.edgecross = fake.api
  await act(async () => render(<App />))
}

afterEach(cleanup)

const heading = () => screen.getByRole('heading', { level: 1 }).textContent
const navigation = () => within(screen.getByRole('navigation'))

describe('navigation', () => {
  it('opens on the devices screen', async () => {
    await open()
    expect(heading()).toBe('Devices')
    expect(navigation().getByRole('button', { current: 'page' }).textContent).toBe('Devices')
  })

  it('opens the screen the app asks for, such as pairing after "Pair again"', async () => {
    await open()
    fake.appShows('pairing')
    expect(heading()).toBe('Pairing')
    fake.appShows('nonsense')
    expect(heading()).toBe('Pairing')
  })

  it.each(['Pairing', 'Layout', 'Settings', 'Devices'])('goes to %s', async (name) => {
    await open()
    await userEvent.click(navigation().getByRole('button', { name }))
    expect(heading()).toBe(name)
    expect(navigation().getByRole('button', { current: 'page' }).textContent).toBe(name)
  })
})

describe('engine status', () => {
  it('is visible on every screen and stays up to date', async () => {
    await open()
    for (const name of ['Devices', 'Layout', 'Settings']) {
      await userEvent.click(navigation().getByRole('button', { name }))
      expect(screen.getByRole('status').textContent).toBe('Engine connected')
    }
    fake.engineBecomes(notRunning)
    expect(screen.getByRole('status').textContent).toBe('Engine not running')
  })

  it('shows the version', async () => {
    await open()
    expect(screen.getByText('Version 1.2.3')).toBeTruthy()
  })

  it('explains how to start an engine that is not running', async () => {
    await open(notRunning)
    await userEvent.click(screen.getByRole('button', { name: 'How to start it' }))
    const dialog = within(screen.getByRole('dialog', { name: 'Start the engine' }))
    expect(dialog.getByLabelText<HTMLInputElement>('Address').value).toBe(endpoint)
    expect(dialog.getByText(/No such file/)).toBeTruthy()
    await userEvent.click(dialog.getByRole('button', { name: 'Close' }))
    expect(screen.queryByRole('dialog')).toBeNull()
  })

  it('closes that explanation for good when the engine starts', async () => {
    await open(notRunning)
    await userEvent.click(screen.getByRole('button', { name: 'How to start it' }))
    fake.engineBecomes(connected)
    expect(screen.queryByRole('dialog')).toBeNull()
    fake.engineBecomes(notRunning)
    expect(screen.queryByRole('dialog')).toBeNull()
  })
})

describe('an open dialog', () => {
  const opener = () => screen.getByRole('button', { name: 'How to start it' })
  const workspace = () => document.getElementById('workspace') as HTMLElement

  it('takes the focus and gives it back', async () => {
    await open(notRunning)
    await userEvent.click(opener())
    expect(screen.getByRole('dialog').contains(document.activeElement)).toBe(true)
    await userEvent.keyboard('{Escape}')
    expect(screen.queryByRole('dialog')).toBeNull()
    expect(document.activeElement).toBe(opener())
  })

  it('closes with Escape wherever the focus is', async () => {
    await open(notRunning)
    await userEvent.click(opener())
    act(() => (document.activeElement as HTMLElement).blur())
    await userEvent.keyboard('{Escape}')
    expect(screen.queryByRole('dialog')).toBeNull()
  })

  it('blocks the screens but not the title bar', async () => {
    await open(notRunning)
    await userEvent.click(opener())
    expect(workspace().hasAttribute('inert')).toBe(true)
    expect(workspace().contains(screen.getByRole('button', { name: 'Close window' }))).toBe(false)
    expect(workspace().contains(screen.getByRole('dialog'))).toBe(false)
    await userEvent.keyboard('{Escape}')
    expect(workspace().hasAttribute('inert')).toBe(false)
  })
})

describe('theme', () => {
  it('shows the stored choice', async () => {
    await open(connected, 'dark')
    await userEvent.click(navigation().getByRole('button', { name: 'Settings' }))
    expect(screen.getByRole<HTMLInputElement>('radio', { name: 'Dark' }).checked).toBe(true)
  })

  it('applies a new choice and keeps showing it', async () => {
    await open()
    await userEvent.click(navigation().getByRole('button', { name: 'Settings' }))
    await userEvent.click(screen.getByRole('radio', { name: 'Light' }))
    expect(fake.api.setTheme).toHaveBeenCalledExactlyOnceWith('light')
    await userEvent.click(navigation().getByRole('button', { name: 'Layout' }))
    await userEvent.click(navigation().getByRole('button', { name: 'Settings' }))
    expect(screen.getByRole<HTMLInputElement>('radio', { name: 'Light' }).checked).toBe(true)
    expect(screen.queryByRole('alert')).toBeNull()
  })

  it('says when the choice could not be saved', async () => {
    await open()
    fake.api.setTheme.mockRejectedValueOnce(new Error('EACCES'))
    await userEvent.click(navigation().getByRole('button', { name: 'Settings' }))
    await userEvent.click(screen.getByRole('radio', { name: 'Dark' }))
    expect(screen.getByRole('alert').textContent).toMatch(/could not be saved/)
    await userEvent.click(screen.getByRole('radio', { name: 'Light' }))
    expect(screen.queryByRole('alert')).toBeNull()
  })
})

describe('title bar', () => {
  it('controls the window', async () => {
    await open()
    await userEvent.click(screen.getByRole('button', { name: 'Minimize' }))
    await userEvent.click(screen.getByRole('button', { name: 'Maximize' }))
    await userEvent.click(screen.getByRole('button', { name: 'Close window' }))
    expect(fake.api.minimizeWindow).toHaveBeenCalledOnce()
    expect(fake.api.toggleMaximizeWindow).toHaveBeenCalledOnce()
    expect(fake.api.closeWindow).toHaveBeenCalledOnce()
  })

  it('offers to restore a maximized window', async () => {
    await open()
    fake.maximizedBecomes(true)
    expect(screen.getByRole('button', { name: 'Restore' })).toBeTruthy()
  })
})

describe('first-run setup', () => {
  const paired: EngineSnapshot = { endpoint, status: { ...connected.status, setUp: true } as EngineSnapshot['status'] }

  it('opens the first time instead of the devices screen', async () => {
    await open(connected, 'system', false)
    expect(heading()).toBe('Welcome to EdgeCross')
  })

  it('is not shown to an engine that is already paired, as after an update', async () => {
    await open(paired, 'system', false)
    expect(heading()).toBe('Devices')
    expect(fake.api.setSetupDone).toHaveBeenCalledWith(true)
  })

  it('is skipped for good, and can run again from Settings', async () => {
    await open(connected, 'system', false)
    await userEvent.click(screen.getByRole('button', { name: 'Skip the setup' }))
    expect(heading()).toBe('Devices')
    expect(fake.api.setSetupDone).toHaveBeenLastCalledWith(true)
    await userEvent.click(navigation().getByRole('button', { name: 'Settings' }))
    await userEvent.click(screen.getByRole('button', { name: 'Run the setup again' }))
    expect(heading()).toBe('Welcome to EdgeCross')
    expect(fake.api.setSetupDone).toHaveBeenLastCalledWith(false)
  })

  it('makes way for another screen chosen in the navigation', async () => {
    await open(connected, 'system', false)
    await userEvent.click(navigation().getByRole('button', { name: 'Layout' }))
    expect(heading()).toBe('Layout')
    expect(fake.api.setSetupDone).not.toHaveBeenCalled()
  })
})
