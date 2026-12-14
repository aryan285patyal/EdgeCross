import { useEffect, useId, useRef, type ReactNode } from 'react'
import './Dialog.css'

interface DialogProps {
  title: string
  /** Called when the user wants to close it with Escape. */
  onClose: () => void
  /** The buttons at the bottom, the main one last. */
  actions: ReactNode
  children: ReactNode
}

/** Open for as long as it is rendered. The rest of the window is blocked meanwhile. */
export function Dialog({ title, onClose, actions, children }: DialogProps): React.JSX.Element {
  const ref = useRef<HTMLDialogElement>(null)
  const titleId = useId()
  useEffect(() => {
    const dialog = ref.current
    dialog?.showModal()
    return () => dialog?.close() // gives the focus back
  }, [])
  return (
    <dialog
      ref={ref}
      className="dialog"
      aria-labelledby={titleId}
      onKeyDown={(event) => {
        if (event.key !== 'Escape') return
        event.preventDefault() // the owner decides, by no longer rendering it
        onClose()
      }}
    >
      <h2 id={titleId}>{title}</h2>
      {children}
      <footer>{actions}</footer>
    </dialog>
  )
}
