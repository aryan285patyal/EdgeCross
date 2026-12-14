// Electron main process: owns the engine connection and the window.
import { join } from 'node:path'
import { app, BrowserWindow, ipcMain, nativeTheme, type WebContents } from 'electron'
import type { EngineSnapshot } from '../shared/engine-status'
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

function createWindow(): void {
  const window = new BrowserWindow({
    width: 960,
    height: 640,
    minWidth: 720,
    minHeight: 480,
    show: false,
    title: 'EdgeCross',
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

  const devServerUrl = process.env['ELECTRON_RENDERER_URL']
  if (!app.isPackaged && devServerUrl) {
    void window.loadURL(devServerUrl)
  } else {
    void window.loadFile(join(__dirname, '../renderer/index.html'))
  }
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

/** The tray's "Open settings" starts the app again; then show the open window. */
function showWindow(): void {
  const [window] = BrowserWindow.getAllWindows()
  if (!window) return
  if (window.isMinimized()) window.restore()
  window.show()
  window.focus()
}

function start(): void {
  handleTheme()
  handleWindowControls()
  ipcMain.handle('engine:get-snapshot', () => snapshot())
  engine.on('status', () => {
    for (const window of BrowserWindow.getAllWindows()) {
      window.webContents.send('engine:snapshot', snapshot())
    }
  })
  engine.start()

  createWindow()
  app.on('activate', () => {
    if (BrowserWindow.getAllWindows().length === 0) createWindow()
  })
}

if (app.requestSingleInstanceLock()) {
  app.on('second-instance', showWindow)
  void app.whenReady().then(start)
} else {
  app.quit()
}

app.on('window-all-closed', () => {
  if (process.platform !== 'darwin') app.quit()
})

app.on('before-quit', () => engine.stop())
