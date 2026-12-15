// @vitest-environment jsdom
import { act, cleanup, fireEvent, render, screen } from '@testing-library/react'
import userEvent from '@testing-library/user-event'
import type { DiagnosticsAnswer } from '@shared/diagnostics'
import type { EngineAnswer, SettingsAnswer, SettingsChanges, SettingsInfo } from '@shared/engine-status'
import { afterEach, describe, expect, it, vi } from 'vitest'
import { SettingsScreen } from './SettingsScreen'

const settings: SettingsInfo = {
  controls: true,
  deadCorner: 10,
  lockKey: 'Scroll Lock',
  lockKeys: ['Scroll Lock', 'Pause', 'none'],
  devices: [
    { name: 'Windows', here: true, hotkey: null, speed: null },
    { name: 'Ubuntu', here: false, hotkey: 'Ctrl+Alt+2', speed: 1.5 }
  ],
  autostart: false,
  shareClipboard: true,
  limits: { deadCorner: 200, minSpeed: 0.25, maxSpeed: 4 },
  problem: null
}

const theme = { choice: 'system' as const, notSaved: false, choose: () => {} }

let exportDiagnostics: ReturnType<typeof vi.fn<() => Promise<DiagnosticsAnswer>>>
let setSettings: ReturnType<typeof vi.fn<(changes: SettingsChanges) => Promise<EngineAnswer>>>

async function open(answer: SettingsAnswer = settings, saved: EngineAnswer = {}) {
  const getSettings = vi.fn(async () => answer)
  setSettings = vi.fn(async (_changes: SettingsChanges) => saved)
  exportDiagnostics = vi.fn(async (): Promise<DiagnosticsAnswer> => ({ path: '/home/me/edgecross-diagnostics.json' }))
  window.edgecross = { getSettings, setSettings, exportDiagnostics } as never
  await act(async () => render(<SettingsScreen theme={theme} />))
}

afterEach(() => {
  cleanup()
  vi.useRealTimers()
})

describe('settings screen', () => {
  it('shows the switching options the engine has', async () => {
    await open()
    expect(screen.getByRole<HTMLInputElement>('radio', { name: 'Scroll Lock' }).checked).toBe(true)
    expect(screen.getByRole<HTMLInputElement>('textbox', { name: 'Hotkey for Ubuntu' }).value).toBe('Ctrl+Alt+2')
    expect(screen.getByRole<HTMLInputElement>('slider', { name: /Pointer speed on Ubuntu/ }).value).toBe('1.5')
    expect(screen.getByText('10 px')).toBeTruthy()
    expect(screen.getByRole<HTMLInputElement>('checkbox', { name: /Start EdgeCross/ }).checked).toBe(false)
  })

  it('saves a new lock key and autostart at once', async () => {
    await open()
    await userEvent.click(screen.getByRole('radio', { name: 'Pause' }))
    await userEvent.click(screen.getByRole('checkbox', { name: /Start EdgeCross/ }))
    expect(setSettings).toHaveBeenCalledWith({ lockKey: 'Pause' })
    expect(setSettings).toHaveBeenCalledWith({ autostart: true })
  })

  it('turns clipboard sharing off', async () => {
    await open()
    const box = screen.getByRole<HTMLInputElement>('checkbox', { name: /Share the clipboard/ })
    expect(box.checked).toBe(true)
    await userEvent.click(box)
    expect(setSettings).toHaveBeenCalledWith({ shareClipboard: false })
  })

  it('saves a slider once it rests', async () => {
    await open()
    vi.useFakeTimers()
    const speed = screen.getByRole('slider', { name: /Pointer speed on Ubuntu/ })
    fireEvent.change(speed, { target: { value: '2' } })
    fireEvent.change(speed, { target: { value: '2.5' } })
    expect(setSettings).not.toHaveBeenCalled()
    await act(async () => vi.advanceTimersByTime(500))
    expect(setSettings).toHaveBeenCalledExactlyOnceWith({ speeds: { Ubuntu: 2.5 } })
  })

  it('shows why the engine refuses a hotkey next to it', async () => {
    await open(settings, { error: '"Ctrl+Banana" is not a key.' })
    const hotkey = screen.getByRole('textbox', { name: 'Hotkey for this computer (Windows)' })
    await userEvent.type(hotkey, 'Ctrl+Banana{Enter}')
    expect(setSettings).toHaveBeenCalledWith({ hotkeys: { Windows: 'Ctrl+Banana' } })
    expect(screen.getAllByText('"Ctrl+Banana" is not a key.').length).toBeGreaterThan(0)
  })

  it('erases a hotkey left empty', async () => {
    await open()
    const hotkey = screen.getByRole('textbox', { name: 'Hotkey for Ubuntu' })
    await userEvent.clear(hotkey)
    await act(async () => hotkey.blur())
    expect(setSettings).toHaveBeenCalledWith({ hotkeys: { Ubuntu: null } })
  })

  it('leaves the switching options to the computer with the keyboard and mouse', async () => {
    await open({ ...settings, controls: false })
    expect(screen.queryByRole('slider')).toBeNull()
    expect(screen.getByText(/set on the computer with the keyboard and mouse/)).toBeTruthy()
    expect(screen.getByRole('checkbox', { name: /Start EdgeCross/ })).toBeTruthy()
  })

  it('says why link.json cannot be used, and when an engine has no settings', async () => {
    await open({ ...settings, problem: 'link.json is not valid JSON.' })
    expect(screen.getByRole('alert').textContent).toBe('link.json is not valid JSON.')
    cleanup()
    await open({ error: 'This engine has no settings yet. Update EdgeCross on this computer.' })
    expect(screen.getByRole('alert').textContent).toMatch(/no settings yet/)
  })

  it('exports diagnostics and says where they went', async () => {
    await open()
    await userEvent.click(screen.getByRole('button', { name: 'Export diagnostics…' }))
    expect(exportDiagnostics).toHaveBeenCalledOnce()
    expect(screen.getByText('Saved to /home/me/edgecross-diagnostics.json')).toBeTruthy()
  })

  it('says nothing when the export is canceled, and why it failed', async () => {
    await open()
    exportDiagnostics.mockResolvedValueOnce({ canceled: true })
    await userEvent.click(screen.getByRole('button', { name: 'Export diagnostics…' }))
    expect(screen.queryByText(/^Saved to/)).toBeNull()
    expect(screen.queryByRole('alert')).toBeNull()
    exportDiagnostics.mockResolvedValueOnce({ error: 'Cannot write /mnt/x.json. Choose another folder.' })
    await userEvent.click(screen.getByRole('button', { name: 'Export diagnostics…' }))
    expect(screen.getByRole('alert').textContent).toMatch(/^Cannot write/)
  })
})
