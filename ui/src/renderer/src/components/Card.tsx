import { useId, type ReactNode } from 'react'
import './Card.css'

interface CardProps {
  title: string
  /** Shown across from the title, for example a status badge. */
  aside?: ReactNode
  children?: ReactNode
}

export function Card({ title, aside, children }: CardProps): React.JSX.Element {
  const titleId = useId()
  return (
    <section className="card" aria-labelledby={titleId}>
      <header className="card-header">
        <h2 id={titleId}>{title}</h2>
        {aside}
      </header>
      {children}
    </section>
  )
}
