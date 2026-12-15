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
    return [device]
  })
}
