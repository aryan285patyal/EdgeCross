import './TouchingScreens.css'

/** The EdgeCross mark: two screens that touch, and the pointer that crossed their edge. */
export function TouchingScreens({ width }: { width: number }): React.JSX.Element {
  return (
    <svg className="touching-screens" width={width} viewBox="0 0 64 36" aria-hidden>
      <rect x="1" y="9" width="27" height="20" rx="1.5" />
      <rect x="28" y="2" width="35" height="32" rx="1.5" />
      <path className="edge" d="M28 9v20" />
      <path className="pointer" d="M35 12l12 5.4-5.2 1.8L39.6 24z" />
    </svg>
  )
}
