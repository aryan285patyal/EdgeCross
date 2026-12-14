import { Icon } from './components/Icon'
import { TouchingScreens } from './components/TouchingScreens'
import { useWindowMaximized } from './hooks'

/** Drawn by the app instead of the OS, so that it looks the same everywhere. */
export function TitleBar(): React.JSX.Element {
  const maximized = useWindowMaximized()
  const { minimizeWindow, toggleMaximizeWindow, closeWindow } = window.edgecross
  return (
    <header className="title-bar">
      <TouchingScreens width={30} />
      EdgeCross
      <div className="window-controls">
        <button type="button" aria-label="Minimize" onClick={() => minimizeWindow()}>
          <Icon name="minimize" />
        </button>
        <button type="button" aria-label={maximized ? 'Restore' : 'Maximize'} onClick={() => toggleMaximizeWindow()}>
          <Icon name={maximized ? 'restore' : 'maximize'} />
        </button>
        <button type="button" aria-label="Close window" onClick={() => closeWindow()}>
          <Icon name="close" />
        </button>
      </div>
    </header>
  )
}
