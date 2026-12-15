// Electron main process: owns the engine connection and the window.
import { join } from 'node:path'
import { app, BrowserWindow, ipcMain, nativeTheme, shell, type WebContents } from 'electron'
import { trustedLinkPrefix, type EngineSnapshot } from '../shared/engine-status'
import { deskColor, isThemeChoice } from '../shared/theme'
import { EngineClient } from './engine-client'
import { defaultEndpoint } from './endpoint'
import { loadTheme, saveTheme } from './theme-store'

const endpoint = defaultEndpoint()
const engine = new EngineClient({ endpoint })

function snapshot(): EngineSnapshot {
  return { endpoint, status: engine.status }
}

function windowColor(): string {
  return nativeTheme.shouldUseDarkColors ? deskColor.dark : deskColor.light
}

/** The engine starts the app with this when a problem notification was clicked. */
const problemArgument = '--problem'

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
  else showMainWindow()
}

/** "Fix it" in the problem window: links open here, the rest runs in the engine. */
async function fixProblem(): Promise<void> {
  const status = engine.status
  const problem = status.state === 'connected' ? status.problem : null
  if (!problem) throw new Error('there is no problem to fix')
  if (problem.fix.action !== 'open-link') return engine.fixProblem(problem.fix.action)
  const link = problem.fix.link ?? ''
  if (!link.startsWith(trustedLinkPrefix)) throw new Error('EdgeCross only opens links to its own pages')
  await shell.openExternal(link)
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

function start(): void {
  handleTheme()
  handleWindowControls()
  ipcMain.handle('engine:get-snapshot', () => snapshot())
  ipcMain.handle('problem:fix', () => fixProblem())
  ipcMain.on('window:open-main', () => showMainWindow())
  engine.on('status', () => {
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
