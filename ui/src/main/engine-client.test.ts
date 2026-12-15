import { createHmac, randomBytes } from 'node:crypto'
import { once } from 'node:events'
import { mkdtempSync, writeFileSync } from 'node:fs'
import { createServer, type Server, type Socket } from 'node:net'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { afterEach, describe, expect, it } from 'vitest'
import type { EngineStatus } from '../shared/engine-status'
import { EngineClient, EngineError } from './engine-client'

// A fake engine speaking the same newline-delimited JSON-RPC as edgecross-engine.
type Reply = (request: { id: unknown; method: string }) => object | null

let counter = 0
function uniqueEndpoint(): string {
  const id = `${process.pid}-${counter++}`
  return process.platform === 'win32'
    ? `\\\\.\\pipe\\edgecross-ui-test-${id}`
    : join(mkdtempSync(join(tmpdir(), 'edgecross-ui-')), 'engine.sock')
}

const servers: Server[] = []
const clients: EngineClient[] = []

async function startFakeEngine(endpoint: string, reply: Reply): Promise<Server> {
  const sockets = new Set<Socket>()
  const server = createServer((socket) => {
    sockets.add(socket)
    socket.on('close', () => sockets.delete(socket))
    let buffered = ''
    socket.on('data', (chunk) => {
      buffered += chunk.toString('utf8')
      let newline: number
      while ((newline = buffered.indexOf('\n')) >= 0) {
        const request = JSON.parse(buffered.slice(0, newline))
        buffered = buffered.slice(newline + 1)
        const response = reply(request)
        if (response) socket.write(JSON.stringify(response) + '\n')
      }
    })
  })
  // Lets tests kill the engine, including open connections.
  ;(server as Server & { destroyAll: () => void }).destroyAll = () => {
    for (const socket of sockets) socket.destroy()
    server.close()
  }
  server.listen(endpoint)
  await once(server, 'listening')
  servers.push(server)
  return server
}

const statusReply: Reply = (request) => ({
  jsonrpc: '2.0',
  id: request.id,
  result: { version: '9.8.7', state: 'running' }
})

function makeClient(endpoint: string): EngineClient {
  const client = new EngineClient({ endpoint, pollIntervalMs: 50, requestTimeoutMs: 200 })
  clients.push(client)
  return client
}

function waitForState(client: EngineClient, state: EngineStatus['state']): Promise<EngineStatus> {
  if (client.status.state === state) return Promise.resolve(client.status)
  return new Promise((resolve) => {
    const listener = (status: EngineStatus): void => {
      if (status.state === state) {
        client.off('status', listener)
        resolve(status)
      }
    }
    client.on('status', listener)
  })
}

afterEach(() => {
  for (const client of clients.splice(0)) client.stop()
  for (const server of servers.splice(0)) {
    ;(server as Server & { destroyAll?: () => void }).destroyAll?.()
  }
})

describe('EngineClient', () => {
  it('starts in the connecting state', () => {
    expect(makeClient(uniqueEndpoint()).status).toEqual({ state: 'connecting' })
  })

  it('reports connected with the engine version', async () => {
    const endpoint = uniqueEndpoint()
    await startFakeEngine(endpoint, statusReply)
    const client = makeClient(endpoint)
    client.start()
    expect(await waitForState(client, 'connected')).toEqual({ state: 'connected', version: '9.8.7' })
  })

  it('reports not-running when nothing listens on the endpoint', async () => {
    const client = makeClient(uniqueEndpoint())
    client.start()
    const status = await waitForState(client, 'not-running')
    expect(status.state).toBe('not-running')
  })

  it('connects once the engine starts later', async () => {
    const endpoint = uniqueEndpoint()
    const client = makeClient(endpoint)
    client.start()
    await waitForState(client, 'not-running')
    await startFakeEngine(endpoint, statusReply)
    expect(await waitForState(client, 'connected')).toMatchObject({ version: '9.8.7' })
  })

  it('reports not-running when the engine stops', async () => {
    const endpoint = uniqueEndpoint()
    const server = await startFakeEngine(endpoint, statusReply)
    const client = makeClient(endpoint)
    client.start()
    await waitForState(client, 'connected')
    ;(server as Server & { destroyAll: () => void }).destroyAll()
    expect((await waitForState(client, 'not-running')).state).toBe('not-running')
  })

  it('treats an engine that stops answering as not running', async () => {
    const endpoint = uniqueEndpoint()
    let answer = true
    await startFakeEngine(endpoint, (request) => (answer ? statusReply(request) : null))
    const client = makeClient(endpoint)
    client.start()
    await waitForState(client, 'connected')
    answer = false
    expect((await waitForState(client, 'not-running')).state).toBe('not-running')
  })

  it('treats an error response as not running', async () => {
    const endpoint = uniqueEndpoint()
    await startFakeEngine(endpoint, (request) => ({
      jsonrpc: '2.0',
      id: request.id,
      error: { code: -32601, message: 'Method not found' }
    }))
    const client = makeClient(endpoint)
    client.start()
    const status = await waitForState(client, 'not-running')
    expect(status).toMatchObject({ reason: expect.stringContaining('Method not found') })
  })

  it('emits a status only when it changes', async () => {
    const endpoint = uniqueEndpoint()
    await startFakeEngine(endpoint, statusReply)
    const client = makeClient(endpoint)
    const seen: EngineStatus[] = []
    client.on('status', (status) => seen.push(status))
    client.start()
    await waitForState(client, 'connected')
    await new Promise((resolve) => setTimeout(resolve, 300)) // several polls
    expect(seen.filter((status) => status.state === 'connected')).toHaveLength(1)
  })
})

describe('EngineClient and problems', () => {
  const problem = {
    kind: 'remote-control-denied',
    device: 'other',
    title: 'Ubuntu did not allow remote control',
    details: 'Click Fix it.',
    fix: { label: 'Ask Ubuntu again', action: 'ask-other-device' }
  }

  it('reports the link and the problem', async () => {
    const endpoint = uniqueEndpoint()
    await startFakeEngine(endpoint, (request) => ({
      jsonrpc: '2.0',
      id: request.id,
      result: { version: '9.8.7', state: 'running', link: { phase: 'connected', peer: 'Ubuntu' }, problem }
    }))
    const client = makeClient(endpoint)
    client.start()
    expect(await waitForState(client, 'connected')).toEqual({
      state: 'connected',
      version: '9.8.7',
      link: { phase: 'connected', peer: 'Ubuntu' },
      problem
    })
  })

  it('asks the engine to fix the problem', async () => {
    const endpoint = uniqueEndpoint()
    const requests: { method: string; params?: unknown }[] = []
    await startFakeEngine(endpoint, (request) => {
      requests.push(request as { method: string; params?: unknown })
      return { jsonrpc: '2.0', id: request.id, result: request.method === 'problem.fix' ? {} : { version: '1' } }
    })
    const client = makeClient(endpoint)
    client.start()
    await waitForState(client, 'connected')
    await client.fixProblem('ask-other-device')
    expect(requests).toContainEqual(
      expect.objectContaining({ method: 'problem.fix', params: { action: 'ask-other-device' } })
    )
  })

  it('passes on a refused fix', async () => {
    const endpoint = uniqueEndpoint()
    await startFakeEngine(endpoint, (request) =>
      request.method === 'problem.fix'
        ? { jsonrpc: '2.0', id: request.id, error: { code: -32601, message: 'Method not found' } }
        : { jsonrpc: '2.0', id: request.id, result: { version: '1' } }
    )
    const client = makeClient(endpoint)
    client.start()
    await waitForState(client, 'connected')
    await expect(client.fixProblem('try-again')).rejects.toThrow('Method not found')
  })
})

describe('EngineClient and pairing', () => {
  const devices = [{ id: 'a1b2', name: 'Ubuntu', address: '10.0.0.2:24850' }]
  const nearby = {
    id: 'c3d4',
    name: 'Laptop',
    ip: '10.0.0.3',
    address: '10.0.0.3:24850',
    paired: false,
    compatible: true,
    appVersion: '1'
  }

  function pairingEngine(requests: { method: string; params?: unknown }[], pairing: object) {
    return (request: { id: unknown; method: string; params?: unknown }) => {
      requests.push(request)
      switch (request.method) {
        case 'engine.status':
          return { jsonrpc: '2.0', id: request.id, result: { version: '1', setUp: true, pairing } }
        case 'devices.list':
          return { jsonrpc: '2.0', id: request.id, result: { devices } }
        case 'devices.nearby':
          return { jsonrpc: '2.0', id: request.id, result: { devices: [nearby], error: null } }
        case 'pairing.enterCode':
          return { jsonrpc: '2.0', id: request.id, error: { code: -32602, message: 'The code has 6 digits.' } }
        case 'layout.get':
          return { jsonrpc: '2.0', id: request.id, result: { devices: [], placements: [], editedAt: null } }
        case 'layout.set':
          return { jsonrpc: '2.0', id: request.id, error: { code: -32602, message: 'DP-1 of Ubuntu is placed twice.' } }
        case 'diagnostics.export':
          return { jsonrpc: '2.0', id: request.id, result: { format: 1, logs: {} } }
        case 'settings.get':
          return { jsonrpc: '2.0', id: request.id, result: settingsResult }
        case 'settings.set':
          return { jsonrpc: '2.0', id: request.id, error: { code: -32602, message: 'The speed for Ubuntu is 9.' } }
        default:
          return { jsonrpc: '2.0', id: request.id, result: {} }
      }
    }
  }

  const settingsResult = {
    controls: true,
    deadCorner: 10,
    lockKey: 'Pause',
    lockKeys: ['Scroll Lock', 'Pause', 'none'],
    devices: [{ name: 'Ubuntu', here: false, hotkey: 'Ctrl+Alt+2', speed: 1.5 }],
    autostart: false,
    shareClipboard: true,
    limits: { deadCorner: 200, minSpeed: 0.25, maxSpeed: 4 },
    problem: null
  }

  it('reports the pairing and the paired devices', async () => {
    const endpoint = uniqueEndpoint()
    await startFakeEngine(endpoint, pairingEngine([], { state: 'showing', code: '123 456' }))
    const client = makeClient(endpoint)
    client.start()
    expect(await waitForState(client, 'connected')).toEqual({
      state: 'connected',
      version: '1',
      setUp: true,
      pairing: { state: 'showing', code: '123 456' },
      devices
    })
  })

  it('asks for the computers on the network only when asked', async () => {
    const endpoint = uniqueEndpoint()
    const requests: { method: string; params?: unknown }[] = []
    await startFakeEngine(endpoint, pairingEngine(requests, { state: 'idle' }))
    const client = makeClient(endpoint)
    client.start()
    await waitForState(client, 'connected')
    // Asking starts discovery, which makes Windows ask about the firewall.
    expect(requests.map((request) => request.method)).not.toContain('devices.nearby')
    expect(await client.nearbyDevices()).toEqual({ devices: [nearby] })
  })

  it('asks the engine to pair and to remove a device', async () => {
    const endpoint = uniqueEndpoint()
    const requests: { method: string; params?: unknown }[] = []
    await startFakeEngine(endpoint, pairingEngine(requests, { state: 'idle' }))
    const client = makeClient(endpoint)
    client.start()
    await waitForState(client, 'connected')
    await client.showPairingCode()
    await client.cancelPairing()
    await client.removeDevice('a1b2')
    expect(requests).toContainEqual(expect.objectContaining({ method: 'pairing.showCode' }))
    expect(requests).toContainEqual(expect.objectContaining({ method: 'pairing.cancel' }))
    expect(requests).toContainEqual(expect.objectContaining({ method: 'devices.remove', params: { id: 'a1b2' } }))
  })

  it('reads the layout and passes on why the engine refuses one', async () => {
    const endpoint = uniqueEndpoint()
    const requests: { method: string; params?: unknown }[] = []
    await startFakeEngine(endpoint, pairingEngine(requests, { state: 'idle' }))
    const client = makeClient(endpoint)
    client.start()
    await waitForState(client, 'connected')
    expect(await client.getLayout()).toEqual({ devices: [], placements: [], editedAt: null, editedBy: null })
    const placements = [{ device: 'Ubuntu', monitor: 'DP-1', x: 600, y: 0 }]
    await expect(client.setLayout(placements)).rejects.toThrow(/^DP-1 of Ubuntu is placed twice\.$/)
    expect(requests).toContainEqual(expect.objectContaining({ method: 'layout.set', params: { placements } }))
  })

  it('reads the settings and passes on why the engine refuses a change', async () => {
    const endpoint = uniqueEndpoint()
    const requests: { method: string; params?: unknown }[] = []
    await startFakeEngine(endpoint, pairingEngine(requests, { state: 'idle' }))
    const client = makeClient(endpoint)
    client.start()
    await waitForState(client, 'connected')
    expect(await client.getSettings()).toEqual(settingsResult)
    const changes = { speeds: { Ubuntu: 9 } }
    await expect(client.setSettings(changes)).rejects.toThrow(/^The speed for Ubuntu is 9\.$/)
    expect(requests).toContainEqual(expect.objectContaining({ method: 'settings.set', params: changes }))
  })

  it('gathers the diagnostics', async () => {
    const endpoint = uniqueEndpoint()
    await startFakeEngine(endpoint, pairingEngine([], { state: 'idle' }))
    const client = makeClient(endpoint)
    client.start()
    await waitForState(client, 'connected')
    expect(await client.exportDiagnostics()).toEqual({ format: 1, logs: {} })
  })

  it('passes on what the engine says is wrong, as it says it', async () => {
    const endpoint = uniqueEndpoint()
    await startFakeEngine(endpoint, pairingEngine([], { state: 'idle' }))
    const client = makeClient(endpoint)
    client.start()
    await waitForState(client, 'connected')
    const refused = client.enterPairingCode('ubuntu.local', '12')
    await expect(refused).rejects.toBeInstanceOf(EngineError)
    await expect(refused).rejects.toThrow(/^The code has 6 digits\.$/)
  })
})

describe('EngineClient and the engine proof', () => {
  function keyFile(): { file: string; secret: Buffer } {
    const secret = randomBytes(32)
    const file = join(mkdtempSync(join(tmpdir(), 'edgecross-key-')), 'local-api.key')
    writeFileSync(file, secret.toString('hex') + '\n')
    return { file, secret }
  }

  function provingEngine(secret: Buffer): Reply {
    return (request) => {
      const { id, method, params } = request as { id: unknown; method: string; params?: { nonce: string } }
      if (method === 'engine.prove') {
        const proof = createHmac('sha256', secret).update(`EdgeCross local API|${params?.nonce}`).digest('hex')
        return { jsonrpc: '2.0', id, result: { proof } }
      }
      return { jsonrpc: '2.0', id, result: { version: '1' } }
    }
  }

  it('uses an engine that proves it can read the key', async () => {
    const { file, secret } = keyFile()
    const endpoint = uniqueEndpoint()
    await startFakeEngine(endpoint, provingEngine(secret))
    const client = new EngineClient({ endpoint, pollIntervalMs: 50, requestTimeoutMs: 200, proofKeyFile: file })
    clients.push(client)
    client.start()
    expect(await waitForState(client, 'connected')).toEqual({ state: 'connected', version: '1' })
  })

  it.each([
    ['proves with another key', provingEngine(randomBytes(32))],
    ['cannot prove anything', statusReply]
  ])('refuses an engine that %s', async (_name, reply) => {
    const { file } = keyFile()
    const endpoint = uniqueEndpoint()
    const requests: string[] = []
    await startFakeEngine(endpoint, (request) => {
      requests.push(request.method)
      return reply(request)
    })
    const client = new EngineClient({ endpoint, pollIntervalMs: 50, requestTimeoutMs: 200, proofKeyFile: file })
    clients.push(client)
    client.start()
    const status = await waitForState(client, 'not-running')
    expect(status).toEqual({ state: 'not-running', reason: expect.stringContaining('another program') })
    expect(requests).not.toContain('engine.status')
  })
})
