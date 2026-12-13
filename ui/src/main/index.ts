// Electron main process: owns the engine connection and the window.
import { join } from 'node:path'
import { app, BrowserWindow, ipcMain } from 'electron'
import type { EngineSnapshot } from '../shared/engine-status'
import { EngineClient } from './engine-client'
import { defaultEndpoint } from './endpoint'

const endpoint = defaultEndpoint()
const engine = new EngineClient({ endpoint })

function snapshot(): EngineSnapshot {
  return { endpoint, status: engine.status }
}

function createWindow(): void {
  const window = new BrowserWindow({
    width: 960,
    height: 640,
    minWidth: 640,
    minHeight: 420,
    show: false,
    title: 'EdgeCross',
    backgroundColor: '#0f1117',
    autoHideMenuBar: true,
    webPreferences: {
      preload: join(__dirname, '../preload/index.js'),
      contextIsolation: true,
      sandbox: true,
      nodeIntegration: false
    }
  })

  window.once('ready-to-show', () => window.show())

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

void app.whenReady().then(() => {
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
})

app.on('window-all-closed', () => {
  if (process.platform !== 'darwin') app.quit()
})

app.on('before-quit', () => engine.stop())
