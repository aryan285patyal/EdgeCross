// @vitest-environment jsdom
import { act, cleanup, fireEvent, render, screen, within } from '@testing-library/react'
import userEvent from '@testing-library/user-event'
import type { EngineAnswer, LayoutAnswer, LayoutInfo, Placement } from '@shared/engine-status'
import { afterEach, describe, expect, it, vi } from 'vitest'
import { LayoutScreen } from './LayoutScreen'

const monitor = (name: string, widthMm: number, heightMm: number) => ({
  name,
  width: 2560,
  height: 1440,
  widthMm,
  heightMm
})

const layout: LayoutInfo = {
  devices: [
    { name: 'Windows', here: true, connected: false, monitors: [monitor('DISPLAY1', 600, 340)] },
    { name: 'Ubuntu', here: false, connected: true, monitors: [monitor('HDMI-1', 530, 300)] }
  ],
  placements: [
    { device: 'Windows', monitor: 'DISPLAY1', x: 0, y: 0 },
    { device: 'Ubuntu', monitor: 'HDMI-1', x: 600, y: 0 }
  ],
  editedAt: Date.UTC(2026, 11, 14, 9, 30),
  editedBy: 'Ubuntu'
}

let getLayout: ReturnType<typeof vi.fn<() => Promise<LayoutAnswer>>>
let setLayout: ReturnType<typeof vi.fn<(placements: Placement[]) => Promise<EngineAnswer>>>

async function open(answer: LayoutAnswer = layout, saved: EngineAnswer = {}) {
  getLayout = vi.fn(async () => answer)
  setLayout = vi.fn(async (_placements: Placement[]) => saved)
  window.edgecross = { getLayout, setLayout } as never
  await act(async () => render(<LayoutScreen />))
}

afterEach(cleanup)

const ubuntuMonitor = () => screen.getByRole('button', { name: /^HDMI-1 of Ubuntu/ })

describe('layout screen', () => {
  it('shows the monitors of both computers and where the pointer crosses', async () => {
    await open()
    expect(screen.getByRole('button', { name: /^DISPLAY1 of Windows, 600 by 340 millimetres/ })).toBeTruthy()
    expect(ubuntuMonitor()).toBeTruthy()
    expect(screen.getByText('1 crossing')).toBeTruthy()
    expect(screen.getAllByTestId('crossing')).toHaveLength(1)
    expect(screen.getByText(/^Last changed on Ubuntu/)).toBeTruthy()
    const legend = within(screen.getByRole('list', { name: 'Computers' }))
    expect(legend.getByText(/Windows \(this computer\)/)).toBeTruthy()
    expect(legend.getByText(/Ubuntu \(connected\)/)).toBeTruthy()
  })

  it('moves a monitor with the arrow keys and saves where it is', async () => {
    await open()
    const save = screen.getByRole('button', { name: 'Save' }) as HTMLButtonElement
    expect(save.disabled).toBe(true)
    fireEvent.keyDown(ubuntuMonitor(), { key: 'ArrowDown' })
    fireEvent.keyDown(ubuntuMonitor(), { key: 'ArrowDown', shiftKey: true })
    expect(save.disabled).toBe(false)
    await userEvent.click(save)
    expect(setLayout).toHaveBeenCalledExactlyOnceWith([
      { device: 'Windows', monitor: 'DISPLAY1', x: 0, y: 0 },
      { device: 'Ubuntu', monitor: 'HDMI-1', x: 600, y: 11 }
    ])
    expect(screen.getByRole('status').textContent).toMatch(/^Saved/)
  })

  it('does not let a monitor cover another', async () => {
    await open()
    fireEvent.keyDown(ubuntuMonitor(), { key: 'ArrowLeft' })
    expect((screen.getByRole('button', { name: 'Save' }) as HTMLButtonElement).disabled).toBe(true)
  })

  it('says when there is no crossing, and undoes changes', async () => {
    await open()
    for (let i = 0; i < 3; i++) fireEvent.keyDown(ubuntuMonitor(), { key: 'ArrowRight' })
    expect(screen.getByText('No crossing yet')).toBeTruthy()
    expect(screen.queryAllByTestId('crossing')).toHaveLength(0)
    await userEvent.click(screen.getByRole('button', { name: 'Undo changes' }))
    expect(screen.getByText('1 crossing')).toBeTruthy()
    expect(setLayout).not.toHaveBeenCalled()
  })

  it('shows why the engine refused the layout', async () => {
    await open(layout, { error: 'The monitors A and B overlap. Move one so that they only touch.' })
    fireEvent.keyDown(ubuntuMonitor(), { key: 'ArrowDown' })
    await userEvent.click(screen.getByRole('button', { name: 'Save' }))
    expect(screen.getByRole('alert').textContent).toMatch(/overlap/)
  })

  it('explains a computer whose monitors are not known yet', async () => {
    await open({
      ...layout,
      devices: [layout.devices[0]!, { name: 'Laptop', here: false, connected: false, monitors: [] }],
      placements: [],
      editedAt: null,
      editedBy: null
    })
    expect(screen.getByText(/^Laptop has not been connected yet/)).toBeTruthy()
    expect(screen.getByText(/^Not saved yet/)).toBeTruthy()
  })

  it('says when the engine has no layout editor', async () => {
    await open({ error: 'This engine has no layout editor. Update EdgeCross on this computer.' })
    expect(screen.getByRole('alert').textContent).toMatch(/no layout editor/)
  })
})
