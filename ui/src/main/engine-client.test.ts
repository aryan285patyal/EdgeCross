import { once } from 'node:events'
import { mkdtempSync } from 'node:fs'
import { createServer, type Server, type Socket } from 'node:net'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { afterEach, describe, expect, it } from 'vitest'
import type { EngineStatus } from '../shared/engine-status'
import { EngineClient } from './engine-client'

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
