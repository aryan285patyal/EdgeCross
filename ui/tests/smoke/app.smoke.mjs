// End-to-end smoke test: real engine + real Electron window.
//
//   npm run build && ENGINE_BIN=<path to edgecross-engine> npm run test:smoke
//
// Optional: SCREENSHOT_DIR=<dir> saves a screenshot of every screen in both themes.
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
const engine = spawn(engineBin, ['--api-only', '--endpoint', endpoint], { stdio: ['ignore', 'pipe', 'inherit'] })
children.push(engine)
let engineOutput = ''
engine.stdout.on('data', (chunk) => (engineOutput += chunk))
await waitFor('the engine to listen', () => engineOutput.includes('listening on'))

// 2. App, pointed at the same endpoint, with its own empty settings folder
const electronBin = createRequire(join(uiDir, 'package.json'))('electron')
const appArgs = ['.', `--remote-debugging-port=${debugPort}`]
appArgs.push(`--user-data-dir=${mkdtempSync(join(tmpdir(), 'edgecross-smoke-settings-'))}`)
if (process.platform === 'linux' && process.env.CI) appArgs.push('--no-sandbox')

/** Starts the app and attaches to its window over the Chrome DevTools Protocol. */
async function openApp() {
  const app = spawn(electronBin, appArgs, {
    cwd: uiDir,
    stdio: 'ignore',
    env: { ...process.env, EDGECROSS_ENDPOINT: endpoint }
  })
  children.push(app)
  const exited = new Promise((resolve) => app.once('exit', resolve))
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

  /** Runs `expression` in the page and returns its value. */
  const evaluate = async (expression) => {
    const { result } = await cdp('Runtime.evaluate', { expression, returnByValue: true, awaitPromise: true })
    if (result.exceptionDetails) throw new Error(result.exceptionDetails.exception.description)
    return result.result.value
  }
  return {
    evaluate,
    text: () => evaluate('document.body.innerText'),
    /** Clicks the button or option with this text or label, where `within` is a CSS selector. */
    click: (name, within = 'body') =>
      evaluate(`{
        const all = [...document.querySelectorAll(${JSON.stringify(`${within} :is(button, label)`)})]
        all.find((e) => (e.ariaLabel ?? e.innerText.trim()) === ${JSON.stringify(name)}).click()
      }`),
    /** 'light' or 'dark'; '' ends it. */
    pretendSystemThemeIs: (value) =>
      cdp('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-color-scheme', value }] }),
    /** Pretends that the window has another size. Without numbers, ends that. */
    resizePage: (width, height) =>
      width
        ? cdp('Emulation.setDeviceMetricsOverride', { width, height, deviceScaleFactor: 0, mobile: false })
        : cdp('Emulation.clearDeviceMetricsOverride'),
    async press(key) {
      const event = { key, code: key, windowsVirtualKeyCode: { Escape: 27 }[key] }
      await cdp('Input.dispatchKeyEvent', { type: 'keyDown', ...event })
      await cdp('Input.dispatchKeyEvent', { type: 'keyUp', ...event })
    },
    async screenshot(name) {
      if (!process.env.SCREENSHOT_DIR) return
      await sleep(300) // lets animations finish
      const { result } = await cdp('Page.captureScreenshot', { format: 'png' })
      writeFileSync(join(process.env.SCREENSHOT_DIR, name), Buffer.from(result.data, 'base64'))
    },
    /** Closes the window with the app's own button, which also ends the app. */
    async close() {
      // Not awaited: the window is gone before it could answer.
      void evaluate(`document.querySelector('[aria-label="Close window"]').click()`)
      const ended = await Promise.race([exited.then(() => true), sleep(10_000)])
      if (!ended) throw new Error('The app did not end after its window was closed')
    }
  }
}

function passed(description) {
  console.log(`OK  ${description}`)
}

function check(description, ok) {
  if (!ok) throw new Error(`Failed: ${description}`)
  passed(description)
}

// 3. The first-run setup, and the engine status
let app = await openApp()
await waitFor('the first-run setup', async () => /Welcome to EdgeCross/.test(await app.text()))
await app.screenshot('setup.png')
await app.click('Skip the setup')
passed('a new user sees the first-run setup and can skip it')
await waitFor('"Engine connected"', async () => {
  const text = await app.text()
  return /Engine connected/.test(text) && /Version \d+\.\d+\.\d+/.test(text)
})
passed('the window shows the connected engine and its version')

// 4. The look: bundled fonts, every screen in both themes
check(
  'the fonts of the app are used',
  await app.evaluate(`(async () => {
    await document.fonts.ready
    const loaded = [...document.fonts].filter((font) => font.status === 'loaded')
    return loaded.some((font) => font.family.includes('Instrument Sans'))
  })()`)
)
/** 'Light' or 'Dark', judged by the red part of the background color. */
const shownTheme = () =>
  app.evaluate(`
    parseInt(getComputedStyle(document.body).backgroundColor.match(/\\d+/)[0]) > 128 ? 'Light' : 'Dark'`)
check('the theme follows the system at first', (await app.evaluate('window.edgecross.getTheme()')) === 'system')
const systemTheme = await shownTheme()
for (const theme of ['Light', 'Dark']) {
  await app.pretendSystemThemeIs(theme.toLowerCase())
  await waitFor(`the ${theme} system theme`, async () => (await shownTheme()) === theme)
}
await app.pretendSystemThemeIs('')
passed('the page follows a change of the system theme')
const otherTheme = systemTheme === 'Light' ? 'Dark' : 'Light'
for (const theme of [systemTheme, otherTheme]) {
  await app.click('Settings', 'nav')
  await app.click(theme)
  await waitFor(`the ${theme} theme`, async () => (await shownTheme()) === theme)
  for (const screen of ['Settings', 'Layout', 'Devices']) {
    await app.click(screen, 'nav')
    const heading = await app.evaluate(`document.querySelector('h1').innerText`)
    if (heading !== screen) throw new Error(`Expected the ${screen} screen, but it shows ${heading}`)
    await app.screenshot(`${screen}-${theme}.png`.toLowerCase())
  }
  passed(`every screen opens in the ${theme} theme`)
}
await app.resizePage(720, 480) // the smallest window, see src/main/index.ts
for (const screen of ['Settings', 'Layout', 'Devices']) {
  await app.click(screen, 'nav')
  await app.screenshot(`${screen}-small.png`.toLowerCase())
  const fits = await app.evaluate(`{
    const panel = document.querySelector('main')
    panel.scrollWidth <= panel.clientWidth
  }`)
  if (!fits) throw new Error(`The ${screen} screen is too wide for the smallest window`)
}
await app.resizePage()
passed('every screen fits into the smallest window')

// 5. "Open settings" in the tray menu, while the app is already open
const second = spawn(electronBin, appArgs, {
  cwd: uiDir,
  stdio: 'ignore',
  env: { ...process.env, EDGECROSS_ENDPOINT: endpoint }
})
children.push(second)
await waitFor('the second start to end', () => second.exitCode !== null)
check('a second start leaves it to the open window', (await app.text()).includes('Engine connected'))

// 6. The theme is remembered
await app.close()
passed('closing the window ends the app')
check('the engine keeps running without the window', engine.exitCode === null)
app = await openApp()
// Not the theme of the system, so this cannot pass by accident.
await waitFor('the remembered theme', async () => (await shownTheme()) === otherTheme)
passed('the theme is remembered after a restart')

// 7. The engine stops
await waitFor('"Engine connected"', async () => /Engine connected/.test(await app.text()))
engine.kill()
await waitFor('"Engine not running"', async () => /Engine not running/.test(await app.text()))
passed('the window notices that the engine stopped')
await app.click('How to start it')
await app.screenshot('dialog.png')
const dialogIsOpen = () => app.evaluate(`document.querySelector('[role=dialog]') !== null`)
/** Whether a click in the middle of this element would reach it. */
const canClick = (selector) =>
  app.evaluate(`{
    const element = document.querySelector(${JSON.stringify(selector)})
    const { x, y, width, height } = element.getBoundingClientRect()
    element.contains(document.elementFromPoint(x + width / 2, y + height / 2))
  }`)
check('the explanation opens', await dialogIsOpen())
check('it blocks the screens', !(await canClick('nav button')))
check('it does not block the window buttons', await canClick('[aria-label="Close window"]'))
await app.press('Escape')
check('Escape closes the explanation', !(await dialogIsOpen()))
await app.screenshot('not-running.png')

cleanup()
process.exit(0)
