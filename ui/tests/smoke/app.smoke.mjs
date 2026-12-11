// End-to-end smoke test: real engine + real Electron window.
// Reads what the window shows over the Chrome DevTools Protocol.
//
//   npm run build && ENGINE_BIN=<path to edgecross-engine> npm run test:smoke
//
// Optional: SCREENSHOT_DIR=<dir> saves a screenshot of each state.
import { spawn } from 'node:child_process'
import { mkdtempSync, writeFileSync } from 'node:fs'
import { createRequire } from 'node:module'
import { tmpdir } from 'node:os'
import { dirname, join } from 'node:path'
import { fileURLToPath } from 'node:url'

const uiDir = join(dirname(fileURLToPath(import.meta.url)), '..', '..')
const engineBin = process.env.ENGINE_BIN
if (!engineBin) throw new Error('Set ENGINE_BIN to the built edgecross-engine')

const endpoint =
  process.platform === 'win32'
    ? `\\\\.\\pipe\\edgecross-smoke-${process.pid}`
    : join(mkdtempSync(join(tmpdir(), 'edgecross-smoke-')), 'engine.sock')
const debugPort = 9000 + (process.pid % 1000)
const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms))

const children = []
function cleanup() {
  for (const child of children) if (child.exitCode === null) child.kill()
}
process.on('exit', cleanup)

async function waitFor(description, check, timeoutMs = 15_000) {
  const deadline = Date.now() + timeoutMs
  let last
  while (Date.now() < deadline) {
    try {
      last = await check()
      if (last) return last
    } catch {
      // not ready yet
    }
    await sleep(200)
  }
  throw new Error(`Timed out waiting for ${description}`)
}

// 1. Engine
const engine = spawn(engineBin, ['--endpoint', endpoint], { stdio: ['ignore', 'pipe', 'inherit'] })
children.push(engine)
let engineOutput = ''
engine.stdout.on('data', (chunk) => (engineOutput += chunk))
await waitFor('the engine to listen', () => engineOutput.includes('listening on'))

// 2. App, pointed at the same endpoint
const electronBin = createRequire(join(uiDir, 'package.json'))('electron')
const appArgs = ['.', `--remote-debugging-port=${debugPort}`]
if (process.platform === 'linux' && process.env.CI) appArgs.push('--no-sandbox')
const app = spawn(electronBin, appArgs, {
  cwd: uiDir,
  stdio: 'ignore',
  env: { ...process.env, EDGECROSS_ENDPOINT: endpoint }
})
children.push(app)

// 3. Attach to the window over CDP
const target = await waitFor('the Electron window', async () => {
  const targets = await (await fetch(`http://127.0.0.1:${debugPort}/json`)).json()
  return targets.find((t) => t.type === 'page')
})
const socket = new WebSocket(target.webSocketDebuggerUrl)
await new Promise((resolve) => socket.addEventListener('open', resolve, { once: true }))
let nextId = 0
const waiting = new Map()
socket.addEventListener('message', (event) => {
  const message = JSON.parse(event.data)
  waiting.get(message.id)?.(message)
  waiting.delete(message.id)
})
const cdp = (method, params = {}) =>
  new Promise((resolve) => {
    const id = ++nextId
    waiting.set(id, resolve)
    socket.send(JSON.stringify({ id, method, params }))
  })
const pageText = async () =>
  (await cdp('Runtime.evaluate', { expression: 'document.body.innerText', returnByValue: true }))
    .result.result.value ?? ''
async function screenshot(name) {
  if (!process.env.SCREENSHOT_DIR) return
  const { result } = await cdp('Page.captureScreenshot', { format: 'png' })
  writeFileSync(join(process.env.SCREENSHOT_DIR, name), Buffer.from(result.data, 'base64'))
}

// 4. Assertions
const connected = await waitFor('"Engine connected"', async () => {
  const text = await pageText()
  return /Engine connected/.test(text) && /Version \d+\.\d+\.\d+/.test(text) && text
})
console.log('OK  window shows: ' + connected.replace(/\s+/g, ' ').trim())
await screenshot('connected.png')

engine.kill()
const notRunning = await waitFor('"Engine not running"', async () => {
  const text = await pageText()
  return /Engine not running/.test(text) && text
})
console.log('OK  window shows: ' + notRunning.replace(/\s+/g, ' ').trim())
await screenshot('not-running.png')

socket.close()
cleanup()
process.exit(0)
