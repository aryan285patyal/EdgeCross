import { describe, expect, it } from 'vitest'
import type { LayoutDevice } from '@shared/engine-status'
import { boundsOf, crossings, overlap, overlapsAny, placeMonitors, snap, toPlacements, type CanvasMonitor } from './geometry'

const monitor = (name: string, widthMm = 600, heightMm = 340) => ({
  name,
  width: 2560,
  height: 1440,
  widthMm,
  heightMm
})
const windows: LayoutDevice = { name: 'Windows', here: true, connected: true, monitors: [monitor('DISPLAY1')] }
const ubuntu: LayoutDevice = {
  name: 'Ubuntu',
  here: false,
  connected: true,
  monitors: [monitor('HDMI-1', 530, 300), monitor('DP-1', 530, 300)]
}

function at(key: string, x: number, y: number, width = 600, height = 340): CanvasMonitor {
  const [device = '', name = ''] = key.split('/')
  return { key, device, deviceIndex: device === 'Windows' ? 0 : 1, monitor: name, x, y, width, height }
}

describe('placeMonitors', () => {
  it('puts monitors where the saved layout has them', () => {
    const placed = placeMonitors(
      [windows, ubuntu],
      [
        { device: 'Windows', monitor: 'DISPLAY1', x: 0, y: 0 },
        { device: 'Ubuntu', monitor: 'HDMI-1', x: -530, y: 20 },
        { device: 'Ubuntu', monitor: 'DP-1', x: -1060, y: 20 }
      ]
    )
    expect(placed.map((m) => [m.key, m.x, m.y, m.width])).toEqual([
      ['Windows/DISPLAY1', 0, 0, 600],
      ['Ubuntu/HDMI-1', -530, 20, 530],
      ['Ubuntu/DP-1', -1060, 20, 530]
    ])
  })

  it('puts a device that was never placed to the right of the others, its monitors side by side', () => {
    const placed = placeMonitors([windows, ubuntu], [{ device: 'Windows', monitor: 'DISPLAY1', x: 0, y: 0 }])
    expect(placed.map((m) => [m.key, m.x, m.y, m.deviceIndex])).toEqual([
      ['Windows/DISPLAY1', 0, 0, 0],
      ['Ubuntu/DP-1', 600, 0, 1],
      ['Ubuntu/HDMI-1', 1130, 0, 1]
    ])
  })

  it('places everything when nothing was saved, and forgets placements of monitors that are gone', () => {
    const placed = placeMonitors([windows, ubuntu], [{ device: 'Ubuntu', monitor: 'VGA-1', x: 5, y: 5 }])
    expect(placed.map((m) => [m.key, m.x])).toEqual([
      ['Windows/DISPLAY1', 0],
      ['Ubuntu/DP-1', 600],
      ['Ubuntu/HDMI-1', 1130]
    ])
  })
})

describe('overlap', () => {
  it('lets monitors touch but not cover each other', () => {
    expect(overlap(at('a/1', 0, 0), at('b/1', 600, 0))).toBe(false)
    expect(overlap(at('a/1', 0, 0), at('b/1', 599.5, 0))).toBe(false)
    expect(overlap(at('a/1', 0, 0), at('b/1', 590, 0))).toBe(true)
    expect(overlap(at('a/1', 0, 0), at('b/1', 0, 340))).toBe(false)
  })

  it('does not count a monitor against itself', () => {
    const a = at('a/1', 0, 0)
    expect(overlapsAny(a, [a, at('b/1', 600, 0)])).toBe(false)
    expect(overlapsAny(a, [a, at('b/1', 300, 100)])).toBe(true)
  })
})

describe('snap', () => {
  const fixed = at('Windows/DISPLAY1', 0, 0)

  it('pulls a nearby edge against the other monitor', () => {
    const moving = at('Ubuntu/HDMI-1', 612, 9, 530, 300)
    expect(snap(moving, [fixed, moving])).toEqual({ x: 600, y: 0 })
  })

  it('also lines up the bottom edges', () => {
    const moving = at('Ubuntu/HDMI-1', -545, 30, 530, 300)
    expect(snap(moving, [fixed, moving])).toEqual({ x: -530, y: 40 })
  })

  it('leaves a monitor alone that is far away', () => {
    const moving = at('Ubuntu/HDMI-1', 700, 500, 530, 300)
    expect(snap(moving, [fixed, moving])).toEqual({ x: 700, y: 500 })
  })
})

describe('crossings', () => {
  it('finds where monitors of different computers touch', () => {
    expect(crossings([at('Windows/DISPLAY1', 0, 0), at('Ubuntu/HDMI-1', 600, 40, 530, 300)])).toEqual([
      { key: 'Windows/DISPLAY1|Ubuntu/HDMI-1', x1: 600, y1: 40, x2: 600, y2: 340 }
    ])
    expect(crossings([at('Windows/DISPLAY1', 0, 0), at('Ubuntu/HDMI-1', 100, -300, 530, 300)])).toEqual([
      { key: 'Windows/DISPLAY1|Ubuntu/HDMI-1', x1: 100, y1: 0, x2: 600, y2: 0 }
    ])
  })

  it('ignores monitors of the same computer and corners that only meet in a point', () => {
    expect(crossings([at('Ubuntu/HDMI-1', 0, 0), at('Ubuntu/DP-1', 600, 0)])).toEqual([])
    expect(crossings([at('Windows/DISPLAY1', 0, 0), at('Ubuntu/HDMI-1', 600, 340)])).toEqual([])
    expect(crossings([at('Windows/DISPLAY1', 0, 0), at('Ubuntu/HDMI-1', 650, 0)])).toEqual([])
  })
})

describe('toPlacements', () => {
  it('rounds to a tenth of a millimetre', () => {
    expect(toPlacements([at('Ubuntu/HDMI-1', 600.04, -12.36)])).toEqual([
      { device: 'Ubuntu', monitor: 'HDMI-1', x: 600, y: -12.4 }
    ])
  })

  it('keeps the places of unplugged monitors for when they come back', () => {
    const saved = [
      { device: 'Ubuntu', monitor: 'HDMI-1', x: 0, y: 0 },
      { device: 'Ubuntu', monitor: 'DP-2', x: 600, y: 0 }
    ]
    expect(toPlacements([at('Ubuntu/HDMI-1', 10, 0)], saved)).toEqual([
      { device: 'Ubuntu', monitor: 'HDMI-1', x: 10, y: 0 },
      { device: 'Ubuntu', monitor: 'DP-2', x: 600, y: 0 }
    ])
  })
})

describe('boundsOf', () => {
  it('covers all monitors, and nothing without monitors', () => {
    expect(boundsOf([at('a/1', -100, 10), at('b/1', 600, -40)])).toEqual({ x: -100, y: -40, width: 1300, height: 390 })
    expect(boundsOf([])).toBeNull()
  })
})
