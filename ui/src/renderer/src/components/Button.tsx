import type { ComponentProps } from 'react'
import './Button.css'

interface ButtonProps extends Omit<ComponentProps<'button'>, 'className'> {
  /** primary: the one main action. danger: removes something. */
  variant?: 'primary' | 'secondary' | 'danger'
}

export function Button({ variant = 'secondary', ...rest }: ButtonProps): React.JSX.Element {
  return <button type="button" className="button" data-variant={variant} {...rest} />
}
