import { useId, type ComponentProps } from 'react'
import './TextField.css'

interface TextFieldProps extends Omit<ComponentProps<'input'>, 'id' | 'className'> {
  label: string
  hint?: string
  /** What is wrong with the text and how to fix it. Replaces the hint. */
  error?: string
  /** For addresses, codes and commands. */
  monospace?: boolean
}

export function TextField({ label, hint, error, monospace, ...rest }: TextFieldProps): React.JSX.Element {
  const id = useId()
  const note = error ?? hint
  return (
    <div className="text-field" data-monospace={monospace} data-invalid={error !== undefined}>
      <label htmlFor={id}>{label}</label>
      <input
        type="text"
        spellCheck={false}
        {...rest}
        id={id}
        aria-invalid={error !== undefined}
        aria-describedby={note ? `${id}-note` : undefined}
      />
      {note ? <p id={`${id}-note`}>{note}</p> : null}
    </div>
  )
}
