// What the UI knows about the engine. Shared by the main process, preload and renderer.

/** What "Fix it" does; docs/ipc.md. */
export type FixAction = 'try-again' | 'ask-other-device' | 'open-link'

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

export type EngineStatus =
  | { state: 'connecting' }
  | {
      state: 'connected'
      version: string
      /** Missing from engines older than these fields. */
      link?: LinkInfo
      problem?: Problem | null
    }
  | { state: 'not-running'; reason: string }

export interface EngineSnapshot {
  /** The named pipe / Unix socket the UI connects to. */
  endpoint: string
  status: EngineStatus
}

const fixActions: readonly string[] = ['try-again', 'ask-other-device', 'open-link']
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
