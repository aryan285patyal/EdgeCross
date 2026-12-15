// Keeps a connection to the local edgecross-engine and reports its status.
// Speaks newline-delimited JSON-RPC 2.0 over a named pipe / Unix socket.
import { EventEmitter } from 'node:events'
import { createConnection, type Socket } from 'node:net'
import { parseLink, parseProblem, type EngineStatus, type FixAction } from '../shared/engine-status'
import { LineDecoder } from './line-decoder'

export interface EngineClientOptions {
  endpoint: string
  /** How often to poll engine.status (and retry connecting). */
  pollIntervalMs?: number
  /** How long to wait for a response before treating the engine as gone. */
  requestTimeoutMs?: number
}

interface Pending {
  resolve: (result: unknown) => void
  reject: (error: Error) => void
  timer: NodeJS.Timeout
}

const MAX_LINE_CHARS = 1024 * 1024

function sameStatus(a: EngineStatus, b: EngineStatus): boolean {
  return JSON.stringify(a) === JSON.stringify(b)
}

export class EngineClient extends EventEmitter<{ status: [EngineStatus] }> {
  private readonly endpoint: string
  private readonly pollIntervalMs: number
  private readonly requestTimeoutMs: number

  private current: EngineStatus = { state: 'connecting' }
  private socket: Socket | null = null
  private connected = false
  private pollTimer: NodeJS.Timeout | null = null
  private nextId = 1
  private readonly pending = new Map<number, Pending>()
  private running = false

  constructor(options: EngineClientOptions) {
    super()
    this.endpoint = options.endpoint
    this.pollIntervalMs = options.pollIntervalMs ?? 2000
    this.requestTimeoutMs = options.requestTimeoutMs ?? 2000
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

    socket.on('connect', () => {
      this.connected = true
      this.refreshStatus()
    })
    socket.on('data', (chunk: string) => {
      for (const line of decoder.push(chunk)) this.onLine(line)
      if (decoder.pendingLength > MAX_LINE_CHARS) {
        this.disconnect(new Error('engine sent an oversized message'))
      }
    })
    socket.on('error', (error) => this.disconnect(error))
    socket.on('close', () => this.disconnect(new Error('connection closed')))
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
  async fixProblem(action: Exclude<FixAction, 'open-link'>): Promise<void> {
    await this.request('problem.fix', { action })
    // Show what the fix did without waiting for the next poll.
    if (this.connected) void this.refreshStatus()
  }

  private async refreshStatus(): Promise<void> {
    try {
      const result = (await this.request('engine.status')) as { version?: unknown; link?: unknown; problem?: unknown }
      if (typeof result?.version !== 'string') throw new Error('engine.status returned no version')
      const status: EngineStatus = { state: 'connected', version: result.version }
      const link = parseLink(result.link)
      if (link) status.link = link
      // Older engines do not say; null means there is no problem.
      if ('problem' in result) status.problem = parseProblem(result.problem)
      this.setStatus(status)
    } catch (error) {
      this.disconnect(error instanceof Error ? error : new Error(String(error)))
    }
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
      request.reject(new Error(`engine error: ${String(message.error.message ?? 'unknown error')}`))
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
