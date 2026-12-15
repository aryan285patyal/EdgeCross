// Runs the UI's EngineClient against the real edgecross-engine binary, so the
// C++ and TypeScript sides of the local API are checked together.
//
//   ENGINE_BIN=<path to edgecross-engine> npm run test:integration
import { type ChildProcess, spawn } from 'node:child_process'
import { once } from 'node:events'
import { existsSync, mkdirSync, mkdtempSync, writeFileSync } from 'node:fs'
import { createConnection } from 'node:net'
import { tmpdir } from 'node:os'
import { dirname, join } from 'node:path'
import { afterEach, beforeAll, describe, expect, it } from 'vitest'
import type { EngineStatus } from '../../src/shared/engine-status'
import { EngineClient } from '../../src/main/engine-client'

const engineBin = process.env.ENGINE_BIN ?? ''

let counter = 0
function uniqueEndpoint(): string {
  const id = `${process.pid}-${counter++}`
  return process.platform === 'win32'
    ? `\\\\.\\pipe\\edgecross-it-${id}`
    : join(mkdtempSync(join(tmpdir(), 'edgecross-it-')), 'engine.sock')
}

const engines: ChildProcess[] = []
const clients: EngineClient[] = []

/** A settings folder of its own, so tests never touch the real one. */
function settingsHome(): { env: NodeJS.ProcessEnv; keyFile: string } {
  const home = mkdtempSync(join(tmpdir(), 'edgecross-home-'))
  const folder = process.platform === 'win32' ? 'EdgeCross' : 'edgecross'
  return { env: { ...process.env, APPDATA: home, XDG_CONFIG_HOME: home }, keyFile: join(home, folder, 'local-api.key') }
}

async function startEngine(endpoint: string, env = settingsHome().env): Promise<ChildProcess> {
  const engine = spawn(engineBin, ['--api-only', '--endpoint', endpoint], { stdio: ['ignore', 'pipe', 'pipe'], env })
  engines.push(engine)
  let output = ''
  await new Promise<void>((resolve, reject) => {
    engine.stdout?.on('data', (chunk: Buffer) => {
      output += chunk.toString()
      if (output.includes('listening on')) resolve()
    })
    engine.once('exit', (code) => reject(new Error(`engine exited early (${code}): ${output}`)))
  })
  return engine
}

function waitForState(client: EngineClient, state: EngineStatus['state']): Promise<EngineStatus> {
  if (client.status.state === state) return Promise.resolve(client.status)
  return new Promise((resolve) => {
    const listener = (status: EngineStatus): void => {
      if (status.state !== state) return
      client.off('status', listener)
      resolve(status)
    }
    client.on('status', listener)
  })
}

function makeClient(endpoint: string): EngineClient {
  const client = new EngineClient({ endpoint, pollIntervalMs: 100, requestTimeoutMs: 1000 })
  clients.push(client)
  client.start()
  return client
}

beforeAll(() => {
  if (!engineBin || !existsSync(engineBin)) {
    throw new Error(`Set ENGINE_BIN to the built edgecross-engine (got "${engineBin}")`)
  }
})

afterEach(async () => {
  for (const client of clients.splice(0)) client.stop()
  for (const engine of engines.splice(0)) {
    if (engine.exitCode === null && engine.signalCode === null) {
      engine.kill()
      await once(engine, 'exit')
    }
  }
})

describe('edgecross-engine local API', () => {
  it('reports "connected" with the engine version', async () => {
    const endpoint = uniqueEndpoint()
    await startEngine(endpoint)
    const status = await waitForState(makeClient(endpoint), 'connected')
    expect(status).toEqual({ state: 'connected', version: expect.stringMatching(/^\d+\.\d+\.\d+$/) })
  })

  it('proves that it runs as this user', async () => {
    const endpoint = uniqueEndpoint()
    const home = settingsHome()
    await startEngine(endpoint, home.env)
    const client = new EngineClient({ endpoint, pollIntervalMs: 100, requestTimeoutMs: 1000, proofKeyFile: home.keyFile })
    clients.push(client)
    client.start()
    expect((await waitForState(client, 'connected')).state).toBe('connected')
  })

  it('is refused when its key is not the one this user has', async () => {
    const endpoint = uniqueEndpoint()
    await startEngine(endpoint)
    const other = settingsHome().keyFile
    mkdirSync(dirname(other), { recursive: true })
    writeFileSync(other, 'ab'.repeat(32))
    const client = new EngineClient({ endpoint, pollIntervalMs: 100, requestTimeoutMs: 1000, proofKeyFile: other })
    clients.push(client)
    client.start()
    expect(await waitForState(client, 'not-running')).toEqual({
      state: 'not-running',
      reason: expect.stringContaining('another program')
    })
  })

  it('reports "not running" before the engine starts and after it stops', async () => {
    const endpoint = uniqueEndpoint()
    const client = makeClient(endpoint)
    await waitForState(client, 'not-running')

    const engine = await startEngine(endpoint)
    await waitForState(client, 'connected')

    engine.kill()
    await once(engine, 'exit')
    await waitForState(client, 'not-running')
  })

  it('refuses to start a second engine on the same endpoint', async () => {
    const endpoint = uniqueEndpoint()
    await startEngine(endpoint)
    const second = spawn(engineBin, ['--api-only', '--endpoint', endpoint], { stdio: 'ignore' })
    const [code] = await once(second, 'exit')
    expect(code).toBe(2)
  })

  it('answers an oversized request with an error and closes the connection', async () => {
    const endpoint = uniqueEndpoint()
    await startEngine(endpoint)
    const socket = createConnection(endpoint)
    await once(socket, 'connect')
    socket.setEncoding('utf8')
    let received = ''
    socket.on('data', (chunk: string) => (received += chunk))
    const closed = once(socket, 'close')

    socket.write('x'.repeat(1024 * 1024 + 1)) // just over the 1 MiB limit, no newline needed
    await closed // the engine must close the connection right away

    const reply = JSON.parse(received.trim())
    expect(reply).toMatchObject({ id: null, error: { code: -32600 } })
  })

  it('prints its version', async () => {
    const child = spawn(engineBin, ['--version'], { stdio: ['ignore', 'pipe', 'ignore'] })
    let output = ''
    child.stdout?.on('data', (chunk: Buffer) => (output += chunk.toString()))
    const [code] = await once(child, 'exit')
    expect(code).toBe(0)
    expect(output).toMatch(/^edgecross-engine \d+\.\d+\.\d+/)
  })
})
