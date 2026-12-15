// Keeps a connection to the local edgecross-engine and reports its status.
// Speaks newline-delimited JSON-RPC 2.0 over a named pipe / Unix socket.
import { createHmac, randomBytes, timingSafeEqual } from 'node:crypto'
import { EventEmitter } from 'node:events'
import { readFileSync } from 'node:fs'
import { createConnection, type Socket } from 'node:net'
import {
  parseDevices,
  parseLink,
  parseLayout,
  parseNearby,
  parsePairing,
  parseProblem,
  parseSettings,
  type EngineStatus,
  type FixAction,
  type LayoutInfo,
  type NearbyAnswer,
  type Placement,
  type SettingsChanges,
  type SettingsInfo
} from '../shared/engine-status'
import { LineDecoder } from './line-decoder'

export interface EngineClientOptions {
  endpoint: string
  /** How often to poll engine.status (and retry connecting). */
  pollIntervalMs?: number
  /** How long to wait for a response before treating the engine as gone. */
  requestTimeoutMs?: number
  /**
   * The engine's local-api.key. If set, an engine must prove that it can read it
   * (engine.prove in docs/ipc.md) before the client trusts it.
   */
  proofKeyFile?: string
}

interface Pending {
  resolve: (result: unknown) => void
  reject: (error: Error) => void
  timer: NodeJS.Timeout
}

const MAX_LINE_CHARS = 1024 * 1024
/** While pairing runs, the code and the result show up this fast. */
const PAIRING_POLL_MS = 400

/** The engine refused a request; the message is for the user. */
export class EngineError extends Error {}

function sameStatus(a: EngineStatus, b: EngineStatus): boolean {
  return JSON.stringify(a) === JSON.stringify(b)
}

export class EngineClient extends EventEmitter<{ status: [EngineStatus] }> {
  private readonly endpoint: string
  private readonly pollIntervalMs: number
  private readonly requestTimeoutMs: number
  private readonly proofKeyFile: string | undefined

  private current: EngineStatus = { state: 'connecting' }
  private socket: Socket | null = null
  private connected = false
  private pollTimer: NodeJS.Timeout | null = null
  private nextId = 1
  private readonly pending = new Map<number, Pending>()
  private running = false
  private pairingTimer: NodeJS.Timeout | null = null

  constructor(options: EngineClientOptions) {
    super()
    this.endpoint = options.endpoint
    this.pollIntervalMs = options.pollIntervalMs ?? 2000
    this.requestTimeoutMs = options.requestTimeoutMs ?? 2000
    this.proofKeyFile = options.proofKeyFile
  }

  get status(): EngineStatus {
    return this.current
  }

  start(): void {
    if (this.running) return
    this.running = true
    this.poll()
    this.pollTimer = setInterval(() => this.poll(), this.pollIntervalMs)
  }

  stop(): void {
    this.running = false
    if (this.pollTimer) clearInterval(this.pollTimer)
    this.pollTimer = null
    if (this.pairingTimer) clearTimeout(this.pairingTimer)
    this.pairingTimer = null
    this.disconnect(new Error('client stopped'))
  }

  private poll(): void {
    if (!this.running) return
    if (!this.socket) {
      this.connect()
      return
    }
    if (this.connected) this.refreshStatus()
  }

  private connect(): void {
    const socket = createConnection(this.endpoint)
    this.socket = socket
    socket.setEncoding('utf8')
    const decoder = new LineDecoder()

    socket.on('connect', () => void this.checkThenUse(socket))
    socket.on('data', (chunk: string) => {
      for (const line of decoder.push(chunk)) this.onLine(line)
      if (decoder.pendingLength > MAX_LINE_CHARS) {
        this.disconnect(new Error('engine sent an oversized message'))
      }
    })
    socket.on('error', (error) => this.disconnect(error))
    socket.on('close', () => this.disconnect(new Error('connection closed')))
  }

  /** Uses the engine once it proved it runs as this user, if that is required. */
  private async checkThenUse(socket: Socket): Promise<void> {
    if (this.proofKeyFile) {
      try {
        await this.check(this.proofKeyFile)
      } catch (error) {
        if (this.socket === socket) this.disconnect(error instanceof Error ? error : new Error(String(error)))
        return
      }
    }
    if (this.socket !== socket) return
    this.connected = true
    void this.refreshStatus()
  }

  private async check(keyFile: string): Promise<void> {
    let secret: Buffer
    try {
      secret = Buffer.from(readFileSync(keyFile, 'utf8').trim(), 'hex')
    } catch {
      throw new Error(`cannot read ${keyFile}, which the engine makes when it starts`)
    }
    const nonce = randomBytes(32).toString('hex')
    const expected = createHmac('sha256', secret).update(`EdgeCross local API|${nonce}`).digest()
    let proof: unknown
    try {
      proof = ((await this.request('engine.prove', { nonce })) as { proof?: unknown })?.proof
    } catch (error) {
      if (!(error instanceof EngineError)) throw error
    }
    const received = typeof proof === 'string' ? Buffer.from(proof, 'hex') : Buffer.alloc(0)
    if (received.length !== expected.length || !timingSafeEqual(received, expected)) {
      throw new Error('another program answers at the engine\'s address, maybe one of another user')
    }
  }

  private disconnect(reason: Error): void {
    const socket = this.socket
    this.socket = null
    this.connected = false
    socket?.removeAllListeners()
    socket?.on('error', () => {}) // ignore errors from a socket we are discarding
    socket?.destroy()

    for (const [id, request] of this.pending) {
      clearTimeout(request.timer)
      request.reject(reason)
      this.pending.delete(id)
    }
    if (socket && this.running) this.setStatus({ state: 'not-running', reason: reason.message })
  }

  /** Runs the fix the engine offers for its problem (problem.fix in docs/ipc.md). */
  async fixProblem(action: Exclude<FixAction, 'open-link' | 'open-pairing'>): Promise<void> {
    await this.act('problem.fix', { action })
  }

  /** Pairing and paired devices (docs/ipc.md). Throw EngineError with a message for the user. */
  showPairingCode(): Promise<void> {
    return this.act('pairing.showCode')
  }
  enterPairingCode(address: string, code: string): Promise<void> {
    return this.act('pairing.enterCode', { address, code })
  }
  cancelPairing(): Promise<void> {
    return this.act('pairing.cancel')
  }
  removeDevice(id: string): Promise<void> {
    return this.act('devices.remove', { id })
  }

  /** The layout editor's view (docs/layout.md). Throws EngineError if the engine has no layout editor. */
  async getLayout(): Promise<LayoutInfo> {
    const layout = parseLayout(await this.request('layout.get'))
    if (!layout) throw new EngineError('The engine sent a layout that makes no sense.')
    return layout
  }
  /** Saves and shares the layout. Throws EngineError with a sentence for the user, such as for overlaps. */
  setLayout(placements: Placement[]): Promise<void> {
    return this.act('layout.set', { placements })
  }

  /** The switching and input options (docs/settings.md). */
  async getSettings(): Promise<SettingsInfo> {
    const settings = parseSettings(await this.request('settings.get'))
    if (!settings) throw new EngineError('The engine sent settings that make no sense.')
    return settings
  }
  /** Saves and applies them at once. Throws EngineError with a sentence for the user. */
  setSettings(changes: SettingsChanges): Promise<void> {
    return this.act('settings.set', changes)
  }

  /** The logs, versions and settings without names (docs/diagnostics.md). */
  async exportDiagnostics(): Promise<Record<string, unknown>> {
    const bundle = await this.request('diagnostics.export')
    if (typeof bundle !== 'object' || bundle === null || Array.isArray(bundle)) {
      throw new EngineError('The engine sent diagnostics that make no sense.')
    }
    return bundle as Record<string, unknown>
  }

  /** The computers discovery found (docs/discovery.md). Starts discovery in the engine if needed. */
  async nearbyDevices(): Promise<NearbyAnswer> {
    return parseNearby(await this.request('devices.nearby'))
  }

  /** Asks the engine to do something, then shows the result without waiting for the next poll. */
  private async act(method: string, params?: object): Promise<void> {
    await this.request(method, params)
    if (this.connected) void this.refreshStatus()
  }

  private async refreshStatus(): Promise<void> {
    try {
      const result = (await this.request('engine.status')) as {
        version?: unknown
        link?: unknown
        problem?: unknown
        setUp?: unknown
        pairing?: unknown
      }
      if (typeof result?.version !== 'string') throw new Error('engine.status returned no version')
      const status: EngineStatus = { state: 'connected', version: result.version }
      const link = parseLink(result.link)
      if (link) status.link = link
      // Older engines do not say; null means there is no problem.
      if ('problem' in result) status.problem = parseProblem(result.problem)
      if (typeof result.setUp === 'boolean') status.setUp = result.setUp
      const pairing = parsePairing(result.pairing)
      if (pairing) {
        // Engines that pair also list the paired devices.
        status.pairing = pairing
        status.devices = parseDevices(await this.request('devices.list'))
      }
      this.setStatus(status)
      this.pollFasterWhilePairing(pairing?.state)
    } catch (error) {
      this.disconnect(error instanceof Error ? error : new Error(String(error)))
    }
  }

  private pollFasterWhilePairing(state: string | undefined): void {
    if (this.pairingTimer || (state !== 'showing' && state !== 'connecting')) return
    this.pairingTimer = setTimeout(() => {
      this.pairingTimer = null
      if (this.running && this.connected) void this.refreshStatus()
    }, PAIRING_POLL_MS)
  }

  private request(method: string, params?: object): Promise<unknown> {
    const socket = this.socket
    if (!socket) return Promise.reject(new Error('not connected'))
    const id = this.nextId++
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        this.pending.delete(id)
        reject(new Error(`engine did not answer ${method} within ${this.requestTimeoutMs} ms`))
      }, this.requestTimeoutMs)
      this.pending.set(id, { resolve, reject, timer })
      socket.write(JSON.stringify({ jsonrpc: '2.0', id, method, ...(params ? { params } : {}) }) + '\n')
    })
  }

  private onLine(line: string): void {
    if (line.trim() === '') return
    let message: { id?: unknown; result?: unknown; error?: { message?: unknown } }
    try {
      message = JSON.parse(line)
    } catch {
      this.disconnect(new Error('engine sent invalid JSON'))
      return
    }
    if (typeof message.id !== 'number') return
    const request = this.pending.get(message.id)
    if (!request) return
    this.pending.delete(message.id)
    clearTimeout(request.timer)
    if (message.error) {
      request.reject(new EngineError(String(message.error.message ?? 'unknown error')))
    } else {
      request.resolve(message.result)
    }
  }

  private setStatus(status: EngineStatus): void {
    if (sameStatus(status, this.current)) return
    this.current = status
    this.emit('status', status)
  }
}
