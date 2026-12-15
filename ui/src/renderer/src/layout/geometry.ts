// The geometry of the layout editor, in millimetres on the shared canvas
// (docs/layout.md). Kept apart from React so that it can be tested alone.
import type { LayoutDevice, Placement } from '@shared/engine-status'

/** A monitor on the canvas. */
export interface CanvasMonitor {
  /** "device/monitor": unique on the canvas. */
  key: string
  device: string
  /** The device's place in the list: 0 is this computer. Chooses the color. */
  deviceIndex: number
  monitor: string
  x: number
  y: number
  width: number
  height: number
}

/** Monitors this close count as touching, as in the engine (Layout::touching). */
export const TOUCHING_MM = 1
/** How far is still close enough to snap to another edge. */
export const SNAP_MM = 25
/** The gap between devices that were never placed. */
const NEW_DEVICE_GAP_MM = 0

export function monitorKey(device: string, monitor: string): string {
  return `${device}/${monitor}`
}

/**
 * The monitors of all devices, where the saved placements put them. Monitors
 * without a placement keep their places within their own device, and each
 * such device goes to the right of what is already placed.
 */
export function placeMonitors(devices: LayoutDevice[], placements: Placement[]): CanvasMonitor[] {
  const placed = new Map(placements.map((place) => [monitorKey(place.device, place.monitor), place]))
  const result: CanvasMonitor[] = []
  const unplaced: { device: LayoutDevice; index: number }[] = []
  devices.forEach((device, index) => {
    let missing = false
    for (const monitor of device.monitors) {
      const place = placed.get(monitorKey(device.name, monitor.name))
      if (place) result.push(canvasMonitor(device, index, monitor.name, place.x, place.y))
      else missing = true
    }
    if (missing) unplaced.push({ device, index })
  })
  for (const { device, index } of unplaced) {
    const bounds = boundsOf(result)
    const left = bounds ? bounds.x + bounds.width + NEW_DEVICE_GAP_MM : 0
    const top = bounds ? bounds.y : 0
    const own = arrangeAsTheDeviceDoes(device)
    const ownBounds = boundsOf(own)
    for (const monitor of own) {
      if (placed.has(monitorKey(device.name, monitor.monitor))) continue
      result.push({
        ...monitor,
        deviceIndex: index,
        x: left + monitor.x - (ownBounds?.x ?? 0),
        y: top + monitor.y - (ownBounds?.y ?? 0)
      })
    }
  }
  return result
}

function canvasMonitor(device: LayoutDevice, index: number, name: string, x: number, y: number): CanvasMonitor {
  const monitor = device.monitors.find((m) => m.name === name)
  return {
    key: monitorKey(device.name, name),
    device: device.name,
    deviceIndex: index,
    monitor: name,
    x,
    y,
    width: monitor?.widthMm ?? 0,
    height: monitor?.heightMm ?? 0
  }
}

/**
 * The device's monitors side by side in millimetres, sorted by name, as a
 * starting point the user then drags into place.
 */
function arrangeAsTheDeviceDoes(device: LayoutDevice): CanvasMonitor[] {
  const sorted = [...device.monitors].sort((a, b) => a.name.localeCompare(b.name))
  const arranged: CanvasMonitor[] = []
  let x = 0
  for (const monitor of sorted) {
    arranged.push({
      key: monitorKey(device.name, monitor.name),
      device: device.name,
      deviceIndex: 0,
      monitor: monitor.name,
      x,
      y: 0,
      width: monitor.widthMm,
      height: monitor.heightMm
    })
    x += monitor.widthMm
  }
  return arranged
}

export interface Bounds {
  x: number
  y: number
  width: number
  height: number
}

export function boundsOf(monitors: Bounds[]): Bounds | null {
  if (monitors.length === 0) return null
  const left = Math.min(...monitors.map((m) => m.x))
  const top = Math.min(...monitors.map((m) => m.y))
  const right = Math.max(...monitors.map((m) => m.x + m.width))
  const bottom = Math.max(...monitors.map((m) => m.y + m.height))
  return { x: left, y: top, width: right - left, height: bottom - top }
}

/** Whether two monitors cover the same place, beyond the touching tolerance. */
export function overlap(a: Bounds, b: Bounds): boolean {
  return (
    Math.min(a.x + a.width, b.x + b.width) - Math.max(a.x, b.x) > TOUCHING_MM &&
    Math.min(a.y + a.height, b.y + b.height) - Math.max(a.y, b.y) > TOUCHING_MM
  )
}

export function overlapsAny(moving: CanvasMonitor, all: CanvasMonitor[]): boolean {
  return all.some((other) => other.key !== moving.key && overlap(moving, other))
}

/**
 * Where a dragged monitor lands: its edges snap to the edges of the others
 * when they are closer than `distance`, separately left/right and top/bottom.
 */
export function snap(moving: CanvasMonitor, all: CanvasMonitor[], distance = SNAP_MM): { x: number; y: number } {
  const others = all.filter((other) => other.key !== moving.key)
  const best = (position: number, size: number, targets: number[]): number => {
    let found = position
    let nearest = distance
    for (const target of targets) {
      // Either the leading or the trailing edge of the moving monitor meets the target.
      for (const candidate of [target, target - size]) {
        const gap = Math.abs(candidate - position)
        if (gap < nearest) {
          nearest = gap
          found = candidate
        }
      }
    }
    return found
  }
  const xs = others.flatMap((other) => [other.x, other.x + other.width])
  const ys = others.flatMap((other) => [other.y, other.y + other.height])
  return { x: best(moving.x, moving.width, xs), y: best(moving.y, moving.height, ys) }
}

/** A stretch where monitors of two different devices touch: the pointer crosses there. */
export interface Crossing {
  key: string
  x1: number
  y1: number
  x2: number
  y2: number
}

export function crossings(monitors: CanvasMonitor[]): Crossing[] {
  const found: Crossing[] = []
  for (let i = 0; i < monitors.length; i++) {
    for (let j = i + 1; j < monitors.length; j++) {
      const a = monitors[i] as CanvasMonitor
      const b = monitors[j] as CanvasMonitor
      if (a.device === b.device) continue
      const shared = sharedEdge(a, b)
      if (shared) found.push({ key: `${a.key}|${b.key}`, ...shared })
    }
  }
  return found
}

function sharedEdge(a: Bounds, b: Bounds): Omit<Crossing, 'key'> | null {
  const overlapOf = (start1: number, end1: number, start2: number, end2: number): [number, number] | null => {
    const start = Math.max(start1, start2)
    const end = Math.min(end1, end2)
    return end - start > TOUCHING_MM ? [start, end] : null
  }
  const close = (p: number, q: number): boolean => Math.abs(p - q) <= TOUCHING_MM
  // a's right edge against b's left edge, or the other way round
  for (const [edgeA, edgeB] of [
    [a.x + a.width, b.x],
    [a.x, b.x + b.width]
  ] as const) {
    if (close(edgeA, edgeB)) {
      const span = overlapOf(a.y, a.y + a.height, b.y, b.y + b.height)
      if (span) return { x1: edgeA, y1: span[0], x2: edgeA, y2: span[1] }
    }
  }
  for (const [edgeA, edgeB] of [
    [a.y + a.height, b.y],
    [a.y, b.y + b.height]
  ] as const) {
    if (close(edgeA, edgeB)) {
      const span = overlapOf(a.x, a.x + a.width, b.x, b.x + b.width)
      if (span) return { x1: span[0], y1: edgeA, x2: span[1], y2: edgeA }
    }
  }
  return null
}

/**
 * The placements to save: positions rounded to a tenth of a millimetre. The
 * `saved` places of monitors that are not on the canvas, because they are
 * unplugged, are kept for when they come back.
 */
export function toPlacements(monitors: CanvasMonitor[], saved: Placement[] = []): Placement[] {
  const round = (value: number): number => Math.round(value * 10) / 10
  const shown = new Set(monitors.map((m) => m.key))
  const away = saved.filter((place) => !shown.has(monitorKey(place.device, place.monitor)))
  return [...monitors.map((m) => ({ device: m.device, monitor: m.monitor, x: round(m.x), y: round(m.y) })), ...away]
}
