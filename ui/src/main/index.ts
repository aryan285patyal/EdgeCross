// Electron main process: owns the engine connection and the window.
import { writeFile } from 'node:fs/promises'
import { hostname, networkInterfaces } from 'node:os'
import { join } from 'node:path'
import { app, BrowserWindow, dialog, ipcMain, nativeTheme, shell, type WebContents } from 'electron'
import {
  trustedLinkPrefix,
  type EngineSnapshot,
  type LayoutAnswer,
  type NearbyAnswer,
  type Placement,
  type SettingsAnswer,
  type SettingsChanges
} from '../shared/engine-status'
import { diagnosticsFile, diagnosticsFileName, type DiagnosticsAnswer } from '../shared/diagnostics'
import { deskColor, isThemeChoice } from '../shared/theme'
import { EngineClient, EngineError } from './engine-client'
import { defaultEndpoint } from './endpoint'
import { installedEngine, startEngine } from './installed-engine'
import { loadSetupDone, saveSetupDone } from './setup-store'
import { loadTheme, saveTheme } from './theme-store'

const endpoint = defaultEndpoint()
// Pipe names on Windows are visible to every user, so another user's program
// could take the engine's; only this user's engine can read this file.
const proofKeyFile =
  process.platform === 'win32' ? join(process.env['APPDATA'] ?? '', 'EdgeCross', 'local-api.key') : undefined
const engine = new EngineClient({ endpoint, proofKeyFile })

function snapshot(): EngineSnapshot {
  return { endpoint, status: engine.status }
}

function windowColor(): string {
  return nativeTheme.shouldUseDarkColors ? deskColor.dark : deskColor.light
}

/** The engine starts the app with this when a problem notification was clicked. */
const problemArgument = '--problem'
/** The engine opens the Layout screen with it, after the monitors changed (docs/layout.md). */
const layoutArgument = '--layout'

let mainWindow: BrowserWindow | null = null
let problemWindow: BrowserWindow | null = null

type WindowKind = 'main' | 'problem'

const windowSizes = {
  main: { width: 960, height: 640, minWidth: 720, minHeight: 480, resizable: true },
  // Small, like a dialog: it explains one problem (docs/problems.md).
  problem: { width: 460, height: 340, minWidth: 460, minHeight: 340, resizable: false }
}

function createWindow(kind: WindowKind): BrowserWindow {
  const window = new BrowserWindow({
    ...windowSizes[kind],
    show: false,
    title: kind === 'problem' ? 'EdgeCross: what happened' : 'EdgeCross',
    frame: false, // the page draws the title bar, so it looks the same on every OS
    backgroundColor: windowColor(), // seen until the page is painted, and while resizing
    webPreferences: {
      preload: join(__dirname, '../preload/index.js'),
      contextIsolation: true,
      sandbox: true,
      nodeIntegration: false
    }
  })

  window.once('ready-to-show', () => window.show())
  const reportMaximized = (): void =>
    window.webContents.send('window:maximized', window.isMaximized())
  window.on('maximize', reportMaximized)
  window.on('unmaximize', reportMaximized)

  const updateColor = (): void => window.setBackgroundColor(windowColor())
  nativeTheme.on('updated', updateColor)
  window.once('closed', () => nativeTheme.off('updated', updateColor))

  // The UI never navigates away or opens other windows.
  window.webContents.setWindowOpenHandler(() => ({ action: 'deny' }))
  window.webContents.on('will-navigate', (event) => event.preventDefault())

  // The page shows the problem window for this hash.
  const hash = kind === 'problem' ? 'problem' : ''
  const devServerUrl = process.env['ELECTRON_RENDERER_URL']
  if (!app.isPackaged && devServerUrl) {
    void window.loadURL(hash ? `${devServerUrl}#${hash}` : devServerUrl)
  } else {
    void window.loadFile(join(__dirname, '../renderer/index.html'), { hash })
  }
  return window
}

function bringToFront(window: BrowserWindow): void {
  if (window.isMinimized()) window.restore()
  window.show()
  window.focus()
}

/** The tray's "Open settings" starts the app again; then show the open window. */
function showMainWindow(): void {
  if (mainWindow && !mainWindow.isDestroyed()) return bringToFront(mainWindow)
  mainWindow = createWindow('main')
}

/** A click on a problem notification, or "What happened?" in the tray. */
function showProblemWindow(): void {
  if (problemWindow && !problemWindow.isDestroyed()) return bringToFront(problemWindow)
  problemWindow = createWindow('problem')
}

function showWindowFor(argv: readonly string[]): void {
  if (argv.includes(problemArgument)) showProblemWindow()
  else if (argv.includes(layoutArgument)) showScreen('layout')
  else showMainWindow()
}

/** Opens the settings window on one of its screens. */
function showScreen(screen: string): void {
  const existing = mainWindow && !mainWindow.isDestroyed()
  showMainWindow()
  const window = mainWindow as BrowserWindow
  if (existing) window.webContents.send('screen:show', screen)
  else window.webContents.once('did-finish-load', () => window.webContents.send('screen:show', screen))
}

/** "Fix it" in the problem window: links and pairing open here, the rest runs in the engine. */
async function fixProblem(): Promise<void> {
  const status = engine.status
  const problem = status.state === 'connected' ? status.problem : null
  if (!problem) throw new Error('there is no problem to fix')
  if (problem.fix.action === 'open-pairing') return showScreen('pairing')
  if (problem.fix.action !== 'open-link') return engine.fixProblem(problem.fix.action)
  const link = problem.fix.link ?? ''
  if (!link.startsWith(trustedLinkPrefix)) throw new Error('EdgeCross only opens links to its own pages')
  await shell.openExternal(link)
}

/** What the other device can use to reach this one: the host name and the IPv4 addresses. */
function thisDevice(): { name: string; addresses: string[] } {
  const addresses = Object.values(networkInterfaces())
    .flat()
    .filter((entry) => entry && entry.family === 'IPv4' && !entry.internal)
    .map((entry) => entry!.address)
  return { name: hostname(), addresses }
}

/** Asks where to save the diagnostics, then writes them there. Nothing is sent anywhere. */
async function exportDiagnostics(page: WebContents): Promise<DiagnosticsAnswer> {
  let bundle: Record<string, unknown>
  try {
    bundle = await engine.exportDiagnostics()
  } catch (error) {
    if (error instanceof EngineError) return { error: `The engine could not gather them: ${error.message}` }
    return { error: 'The engine did not answer. Check that it runs, then try again.' }
  }
  const options = {
    title: 'Export diagnostics',
    defaultPath: join(app.getPath('documents'), diagnosticsFileName(new Date())),
    filters: [{ name: 'Diagnostics', extensions: ['json'] }]
  }
  const window = BrowserWindow.fromWebContents(page)
  const choice = window ? await dialog.showSaveDialog(window, options) : await dialog.showSaveDialog(options)
  if (choice.canceled || !choice.filePath) return { canceled: true }
  const versions = {
    version: app.getVersion(),
    electron: process.versions.electron ?? '',
    chrome: process.versions.chrome ?? ''
  }
  try {
    await writeFile(choice.filePath, diagnosticsFile(bundle, versions), 'utf8')
  } catch {
    return { error: `Cannot write ${choice.filePath}. Choose another folder.` }
  }
  return { path: choice.filePath }
}

/** Pairing requests from the page. A refusal comes back as `{ error }` with the engine's sentence. */
function handlePairing(): void {
  const answer = async (work: () => Promise<void>): Promise<{ error?: string }> => {
    try {
      await work()
      return {}
    } catch (error) {
      if (error instanceof EngineError) return { error: error.message }
      return { error: 'The engine did not answer. Check that it runs, then try again.' }
    }
  }
  ipcMain.handle('pairing:show-code', () => answer(() => engine.showPairingCode()))
  ipcMain.handle('pairing:enter-code', (_event, address: unknown, code: unknown) =>
    answer(() => engine.enterPairingCode(String(address), String(code)))
  )
  ipcMain.handle('pairing:cancel', () => answer(() => engine.cancelPairing()))
  ipcMain.handle('devices:remove', (_event, id: unknown) => answer(() => engine.removeDevice(String(id))))
  ipcMain.handle('device:this', () => thisDevice())
  ipcMain.handle('layout:get', async (): Promise<LayoutAnswer> => {
    try {
      return await engine.getLayout()
    } catch (error) {
      // Engines from before the layout editor do not know the method.
      if (error instanceof EngineError) return { error: 'This engine has no layout editor. Update EdgeCross on this computer.' }
      return { error: 'The engine did not answer. Check that it runs.' }
    }
  })
  ipcMain.handle('layout:set', (_event, placements: unknown) =>
    answer(() => engine.setLayout(Array.isArray(placements) ? (placements as Placement[]) : []))
  )
  ipcMain.handle('settings:get', async (): Promise<SettingsAnswer> => {
    try {
      return await engine.getSettings()
    } catch (error) {
      // Engines from before the Settings screen do not know the method.
      if (error instanceof EngineError) {
        return { error: 'This engine has no settings yet. Update EdgeCross on this computer.' }
      }
      return { error: 'The engine did not answer. Check that it runs.' }
    }
  })
  ipcMain.handle('settings:set', (_event, changes: unknown) => {
    const asked = typeof changes === 'object' && changes !== null ? (changes as SettingsChanges) : {}
    return answer(() => engine.setSettings(asked))
  })
  ipcMain.handle('diagnostics:export', (event) => exportDiagnostics(event.sender))
  ipcMain.handle('devices:nearby', async (): Promise<NearbyAnswer> => {
    try {
      return await engine.nearbyDevices()
    } catch (error) {
      // Engines from before discovery do not know the method.
      if (error instanceof EngineError) {
        return { devices: [], error: 'This engine cannot look for other computers. Update EdgeCross on this computer.' }
      }
      return { devices: [], error: 'The engine did not answer. Check that it runs.' }
    }
  })
}

function handleWindowControls(): void {
  const windowOf = (page: WebContents): BrowserWindow | null => BrowserWindow.fromWebContents(page)
  ipcMain.on('window:minimize', ({ sender }) => windowOf(sender)?.minimize())
  ipcMain.on('window:close', ({ sender }) => windowOf(sender)?.close())
  ipcMain.on('window:toggle-maximize', ({ sender }) => {
    const window = windowOf(sender)
    if (window?.isMaximized()) window.unmaximize()
    else window?.maximize()
  })
  ipcMain.handle('window:is-maximized', ({ sender }) => windowOf(sender)?.isMaximized() ?? false)
}

/** The page follows `themeSource` through the CSS color scheme. */
function handleTheme(): void {
  const file = join(app.getPath('userData'), 'appearance.json')
  nativeTheme.themeSource = loadTheme(file)
  ipcMain.handle('theme:get', () => nativeTheme.themeSource)
  ipcMain.handle('theme:set', (_event, theme: unknown) => {
    if (!isThemeChoice(theme)) throw new Error('unknown theme')
    nativeTheme.themeSource = theme
    saveTheme(file, theme)
  })
}

/** Whether the first-run setup was finished (docs/first-run.md). */
function handleSetup(): void {
  const file = join(app.getPath('userData'), 'setup.json')
  ipcMain.handle('setup:get', () => loadSetupDone(file))
  ipcMain.handle('setup:set', (_event, done: unknown) => saveSetupDone(file, done === true))
}

function start(): void {
  handleTheme()
  handleSetup()
  handleWindowControls()
  handlePairing()
  ipcMain.handle('engine:get-snapshot', () => snapshot())
  ipcMain.handle('problem:fix', () => fixProblem())
  ipcMain.on('window:open-main', () => showMainWindow())
  // An installed app starts its engine once, if the engine does not run yet.
  let engineToStart = app.isPackaged ? installedEngine(process.execPath, process.platform) : null
  engine.on('status', () => {
    if (engineToStart && engine.status.state === 'not-running') {
      startEngine(engineToStart)
      engineToStart = null
    } else if (engine.status.state === 'connected') {
      engineToStart = null // it was running already
    }
    for (const window of BrowserWindow.getAllWindows()) {
      window.webContents.send('engine:snapshot', snapshot())
    }
  })
  engine.start()

  showWindowFor(process.argv)
  app.on('activate', () => {
    if (BrowserWindow.getAllWindows().length === 0) showMainWindow()
  })
}

if (app.requestSingleInstanceLock()) {
  app.on('second-instance', (_event, argv) => showWindowFor(argv))
  void app.whenReady().then(start)
} else {
  app.quit()
}

app.on('window-all-closed', () => {
  if (process.platform !== 'darwin') app.quit()
})

app.on('before-quit', () => engine.stop())
