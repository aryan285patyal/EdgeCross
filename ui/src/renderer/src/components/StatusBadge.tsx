import './StatusBadge.css'

interface StatusBadgeProps {
  tone: 'ok' | 'wait' | 'bad' | 'neutral'
  /** Always says the status too, so nobody needs the color to understand it. */
  children: string
}

export function StatusBadge({ tone, children }: StatusBadgeProps): React.JSX.Element {
  return (
    <span className="status-badge" data-tone={tone}>
      {children}
    </span>
  )
}
