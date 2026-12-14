// @vitest-environment jsdom
import { act, cleanup, render, screen, within } from '@testing-library/react'
import userEvent from '@testing-library/user-event'
import type { EngineSnapshot } from '@shared/engine-status'
import type { ThemeChoice } from '@shared/theme'
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest'
import App from './App'

const endpoint = '/run/user/1000/edgecross/engine.sock'
const connected: EngineSnapshot = { endpoint, status: { state: 'connected', version: '1.2.3' } }
const notRunning: EngineSnapshot = { endpoint, status: { state: 'not-running', reason: 'ENOENT' } }

// Stands in for what the preload script offers.
function fakeApi(snapshot: EngineSnapshot, theme: ThemeChoice) {
  let onSnapshot = (_: EngineSnapshot): void => {}
  let onMaximized = (_: boolean): void => {}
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
      onWindowMaximized: vi.fn((listener: typeof onMaximized) => {
        onMaximized = listener
        return () => {}
      })
    },
    engineBecomes: (next: EngineSnapshot) => act(() => onSnapshot(next)),
    maximizedBecomes: (next: boolean) => act(() => onMaximized(next))
  }
}

let fake: ReturnType<typeof fakeApi>

async function open(snapshot = connected, theme: ThemeChoice = 'system') {
  fake = fakeApi(snapshot, theme)
  window.edgecross = fake.api
  await act(async () => render(<App />))
}

beforeEach(() => {
  // jsdom has no modal dialogs.
  HTMLDialogElement.prototype.showModal ??= function (this: HTMLDialogElement) {
    this.open = true
  }
  HTMLDialogElement.prototype.close ??= function (this: HTMLDialogElement) {
    this.open = false
    this.dispatchEvent(new Event('close'))
  }
})
afterEach(cleanup)

const heading = () => screen.getByRole('heading', { level: 1 }).textContent
const navigation = () => within(screen.getByRole('navigation'))

describe('navigation', () => {
  it('opens on the devices screen', async () => {
    await open()
    expect(heading()).toBe('Devices')
    expect(navigation().getByRole('button', { current: 'page' }).textContent).toBe('Devices')
  })

  it.each(['Layout', 'Settings', 'Devices'])('goes to %s', async (name) => {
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
    await userEvent.click(dialog.getByRole('button', { name: 'Close' }))
    expect(screen.queryByRole('dialog')).toBeNull()
  })

  it('closes that explanation when the engine starts', async () => {
    await open(notRunning)
    await userEvent.click(screen.getByRole('button', { name: 'How to start it' }))
    fake.engineBecomes(connected)
    expect(screen.queryByRole('dialog')).toBeNull()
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
