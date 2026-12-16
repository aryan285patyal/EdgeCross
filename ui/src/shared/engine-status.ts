// What the UI knows about the engine. Shared by the main process, preload and renderer.

/** What "Fix it" does; docs/ipc.md. */
export type FixAction = 'try-again' | 'ask-other-device' | 'open-link' | 'open-pairing'

/** Something keeps the devices from sharing, with the next step; docs/problems.md. */
export interface Problem {
  kind: string
  /** Where it happened. The fix may still run on this device. */
  device: 'this' | 'other'
  title: string
  details: string
  fix: { label: string; action: FixAction; link?: string }
}

export type LinkPhase = 'disconnected' | 'connected' | 'controlling' | 'controlled'

export interface LinkInfo {
  phase: LinkPhase
  /** What to call the other device; missing while disconnected. */
  peer?: string
}

/** How pairing goes; docs/pairing.md. */
export interface PairingInfo {
  state: 'idle' | 'showing' | 'connecting' | 'paired' | 'failed'
  /** "123 456", while this device shows it. */
  code?: string
  /** The other device, once it said its name. */
  device?: string
  /** What went wrong, for the user. */
  message?: string
}

/** A device this one is paired with. */
export interface PairedDevice {
  id: string
  name: string
  /** Where this device connects to it, if it does. */
  address?: string
  /** Whether the link shares with it now. Missing from older engines. */
  connected?: boolean
  /** The round trip to it in milliseconds, while connected; null if unknown. */
  latencyMs?: number | null
}

/** A computer that discovery found on the network; docs/discovery.md. */
export interface NearbyDevice {
  id: string
  name: string
  /** The IP address it announced itself from. */
  ip: string
  /** "ip:port" for pairing, if it accepts pairing. */
  address?: string
  paired: boolean
  /** Whether its version can share with this one. */
  compatible: boolean
  appVersion: string
}

export interface NearbyAnswer {
  devices: NearbyDevice[]
  /** Why no devices can be found, for the user. */
  error?: string
}

/** The answer to a request from the page: `error` says why the engine refused. */
export interface EngineAnswer {
  error?: string
}

/** What the other device can use to reach this one. */
export interface ThisDevice {
  name: string
  addresses: string[]
}

export type EngineStatus =
  | { state: 'connecting' }
  | {
      state: 'connected'
      version: string
      /** Missing from engines older than these fields. */
      link?: LinkInfo
      problem?: Problem | null
      /** Whether a device is paired. */
      setUp?: boolean
      pairing?: PairingInfo
      devices?: PairedDevice[]
    }
  | { state: 'not-running'; reason: string }

export interface EngineSnapshot {
  /** The named pipe / Unix socket the UI connects to. */
  endpoint: string
  status: EngineStatus
}

const fixActions: readonly string[] = ['try-again', 'ask-other-device', 'open-link', 'open-pairing']
const pairingStates: readonly string[] = ['idle', 'showing', 'connecting', 'paired', 'failed']
const linkPhases: readonly string[] = ['disconnected', 'connected', 'controlling', 'controlled']

function isRecord(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null && !Array.isArray(value)
}

/** The problem in an engine.status result, or null if there is none or it makes no sense. */
export function parseProblem(value: unknown): Problem | null {
  if (!isRecord(value) || !isRecord(value.fix)) return null
  const { kind, device, title, details } = value
  const { label, action, link } = value.fix
  if (typeof kind !== 'string' || typeof title !== 'string' || typeof details !== 'string') return null
  if (device !== 'this' && device !== 'other') return null
  if (typeof label !== 'string' || typeof action !== 'string' || !fixActions.includes(action)) return null
  if (action === 'open-link' && typeof link !== 'string') return null
  const fix: Problem['fix'] = { label, action: action as FixAction }
  if (action === 'open-link') fix.link = link as string
  return { kind, device, title, details, fix }
}

/** The link in an engine.status result, or undefined if it makes no sense. */
export function parseLink(value: unknown): LinkInfo | undefined {
  if (!isRecord(value) || typeof value.phase !== 'string' || !linkPhases.includes(value.phase)) return undefined
  const link: LinkInfo = { phase: value.phase as LinkPhase }
  if (typeof value.peer === 'string') link.peer = value.peer
  return link
}

/** Only links to EdgeCross's own pages are opened from a problem. */
export const trustedLinkPrefix = 'https://github.com/aryan285patyal/EdgeCross/'

/** The pairing in an engine.status result, or undefined if it makes no sense. */
export function parsePairing(value: unknown): PairingInfo | undefined {
  if (!isRecord(value) || typeof value.state !== 'string' || !pairingStates.includes(value.state)) return undefined
  const pairing: PairingInfo = { state: value.state as PairingInfo['state'] }
  for (const key of ['code', 'device', 'message'] as const) {
    const field = value[key]
    if (typeof field === 'string') pairing[key] = field
  }
  return pairing
}

/** The devices in a devices.list result; entries that make no sense are left out. */
export function parseDevices(value: unknown): PairedDevice[] {
  if (!isRecord(value) || !Array.isArray(value.devices)) return []
  return value.devices.flatMap((entry: unknown): PairedDevice[] => {
    if (!isRecord(entry) || typeof entry.id !== 'string' || typeof entry.name !== 'string') return []
    const device: PairedDevice = { id: entry.id, name: entry.name }
    if (typeof entry.address === 'string') device.address = entry.address
    if (typeof entry.connected === 'boolean') device.connected = entry.connected
    if (typeof entry.latencyMs === 'number' || entry.latencyMs === null) device.latencyMs = entry.latencyMs
    return [device]
  })
}

/** The devices in a devices.nearby result; entries that make no sense are left out. */
export function parseNearby(value: unknown): NearbyAnswer {
  if (!isRecord(value) || !Array.isArray(value.devices)) return { devices: [], error: 'The engine gave no list.' }
  const devices = value.devices.flatMap((entry: unknown): NearbyDevice[] => {
    if (!isRecord(entry)) return []
    const { id, name, ip, address, paired, compatible, appVersion } = entry
    if (typeof id !== 'string' || typeof name !== 'string' || typeof ip !== 'string') return []
    const device: NearbyDevice = {
      id,
      name,
      ip,
      paired: paired === true,
      compatible: compatible !== false,
      appVersion: typeof appVersion === 'string' ? appVersion : ''
    }
    if (typeof address === 'string') device.address = address
    return [device]
  })
  const answer: NearbyAnswer = { devices }
  if (typeof value.error === 'string') answer.error = value.error
  return answer
}

/** A monitor as the layout editor gets it; docs/layout.md. */
export interface LayoutMonitor {
  name: string
  /** In the device's desktop pixels. */
  width: number
  height: number
  /** The visible area. */
  widthMm: number
  heightMm: number
}

export interface LayoutDevice {
  name: string
  /** This computer. */
  here: boolean
  /** The other computer, while the two are connected. */
  connected: boolean
  /** Empty for a computer that was never connected. */
  monitors: LayoutMonitor[]
}

/** Where a monitor is on the shared canvas: its top-left corner in millimetres. */
export interface Placement {
  device: string
  monitor: string
  x: number
  y: number
}

export interface LayoutInfo {
  devices: LayoutDevice[]
  placements: Placement[]
  /** Milliseconds since 1970; null if the layout was never edited. */
  editedAt: number | null
  editedBy: string | null
}

export type LayoutAnswer = LayoutInfo | { error: string }

const finite = (value: unknown): value is number => typeof value === 'number' && Number.isFinite(value)

/** The result of layout.get, or null if it makes no sense. Entries that make no sense are left out. */
export function parseLayout(value: unknown): LayoutInfo | null {
  if (!isRecord(value) || !Array.isArray(value.devices) || !Array.isArray(value.placements)) return null
  const devices = value.devices.flatMap((entry: unknown): LayoutDevice[] => {
    if (!isRecord(entry) || typeof entry.name !== 'string' || !Array.isArray(entry.monitors)) return []
    const monitors = entry.monitors.flatMap((m: unknown): LayoutMonitor[] => {
      if (!isRecord(m) || typeof m.name !== 'string') return []
      const { width, height, widthMm, heightMm } = m
      if (!finite(width) || !finite(height) || !finite(widthMm) || !finite(heightMm)) return []
      if (widthMm <= 0 || heightMm <= 0) return []
      return [{ name: m.name, width, height, widthMm, heightMm }]
    })
    return [{ name: entry.name, here: entry.here === true, connected: entry.connected === true, monitors }]
  })
  const placements = value.placements.flatMap((entry: unknown): Placement[] => {
    if (!isRecord(entry) || typeof entry.device !== 'string' || typeof entry.monitor !== 'string') return []
    if (!finite(entry.x) || !finite(entry.y)) return []
    return [{ device: entry.device, monitor: entry.monitor, x: entry.x, y: entry.y }]
  })
  return {
    devices,
    placements,
    editedAt: finite(value.editedAt) ? value.editedAt : null,
    editedBy: typeof value.editedBy === 'string' ? value.editedBy : null
  }
}

/** A computer on the Settings screen: this one first, then the paired ones. */
export interface SettingsDevice {
  name: string
  here: boolean
  /** Jumps straight to it, such as "Ctrl+Alt+2"; null for none. */
  hotkey: string | null
  /** How fast the pointer moves on it, times its physical speed; null for this computer. */
  speed: number | null
}

/** The switching and input options (docs/settings.md). */
export interface SettingsInfo {
  /** Whether this computer has the keyboard and mouse, so the switching options apply here. */
  controls: boolean
  deadCorner: number
  lockKey: string
  lockKeys: string[]
  devices: SettingsDevice[]
  /** Null if it cannot be read. */
  autostart: boolean | null
  /** Whether copying on one computer and pasting on the other works (issue #37). */
  shareClipboard: boolean
  limits: { deadCorner: number; minSpeed: number; maxSpeed: number }
  /** Why link.json cannot be used; then the rest are the defaults. */
  problem: string | null
}

export type SettingsAnswer = SettingsInfo | { error: string }

/** What settings.set changes; everything is optional. */
export interface SettingsChanges {
  deadCorner?: number
  lockKey?: string
  hotkeys?: Record<string, string | null>
  speeds?: Record<string, number>
  autostart?: boolean
  shareClipboard?: boolean
}

/** The result of settings.get, or null if it makes no sense. */
export function parseSettings(value: unknown): SettingsInfo | null {
  if (!isRecord(value) || !Array.isArray(value.devices) || !Array.isArray(value.lockKeys)) return null
  if (!finite(value.deadCorner) || typeof value.lockKey !== 'string' || !isRecord(value.limits)) return null
  const { deadCorner, minSpeed, maxSpeed } = value.limits
  if (!finite(deadCorner) || !finite(minSpeed) || !finite(maxSpeed)) return null
  const devices = value.devices.flatMap((entry: unknown): SettingsDevice[] => {
    if (!isRecord(entry) || typeof entry.name !== 'string') return []
    return [
      {
        name: entry.name,
        here: entry.here === true,
        hotkey: typeof entry.hotkey === 'string' ? entry.hotkey : null,
        speed: finite(entry.speed) ? entry.speed : null
      }
    ]
  })
  return {
    controls: value.controls === true,
    deadCorner: value.deadCorner,
    lockKey: value.lockKey,
    lockKeys: value.lockKeys.filter((key: unknown): key is string => typeof key === 'string'),
    devices,
    autostart: typeof value.autostart === 'boolean' ? value.autostart : null,
    shareClipboard: value.shareClipboard !== false,
    limits: { deadCorner, minSpeed, maxSpeed },
    problem: typeof value.problem === 'string' ? value.problem : null
  }
}
