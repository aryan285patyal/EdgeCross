import { useEffect, useId, useLayoutEffect, useRef, type ReactNode } from 'react'
import { createPortal } from 'react-dom'
import './Dialog.css'

interface DialogProps {
  title: string
  /** Called when the user wants to close it with Escape. */
  onClose: () => void
  /** The buttons at the bottom, the main one last. */
  actions: ReactNode
  children: ReactNode
}

/**
 * Open for as long as it is rendered. Blocks the screens meanwhile, but not the
 * title bar. The browser's own modal dialog would block that too, and with it
 * moving and closing the window.
 */
export function Dialog({ title, onClose, actions, children }: DialogProps): React.JSX.Element {
  const ref = useRef<HTMLDivElement>(null)
  const titleId = useId()

  useLayoutEffect(() => {
    const opener = document.activeElement
    const workspace = document.getElementById('workspace')
    workspace?.setAttribute('inert', '')
    ref.current?.focus()
    return () => {
      workspace?.removeAttribute('inert')
      if (opener instanceof HTMLElement) opener.focus()
    }
  }, [])

  useEffect(() => {
    const onKeyDown = (event: KeyboardEvent): void => {
      if (event.key === 'Escape') onClose()
    }
    document.addEventListener('keydown', onKeyDown)
    return () => document.removeEventListener('keydown', onKeyDown)
  }, [onClose])

  return createPortal(
    <div className="dialog-backdrop">
      <div ref={ref} className="dialog" role="dialog" aria-modal aria-labelledby={titleId} tabIndex={-1}>
        <h2 id={titleId}>{title}</h2>
        {children}
        <footer>{actions}</footer>
      </div>
    </div>,
    document.body
  )
}
