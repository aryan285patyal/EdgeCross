import { useCallback, useEffect, useMemo, useRef, useState, type KeyboardEvent, type PointerEvent } from 'react'
import type { LayoutInfo } from '@shared/engine-status'
import { Button } from '../components/Button'
import { Card } from '../components/Card'
import { StatusBadge } from '../components/StatusBadge'
import {
  boundsOf,
  crossings,
  overlapsAny,
  placeMonitors,
  snap,
  toPlacements,
  type CanvasMonitor
} from '../layout/geometry'
import './LayoutScreen.css'

const REFRESH_MS = 3000
const MARGIN_MM = 80
/** Arrow keys move a monitor this far; with Shift, 1 mm. */
const KEY_STEP_MM = 10

/** The monitors of every paired computer on one canvas, arranged the way they stand on the desk (docs/layout.md). */
export function LayoutScreen(): React.JSX.Element {
  const [info, setInfo] = useState<LayoutInfo | null>(null)
  const [error, setError] = useState<string | null>(null)
  const [monitors, setMonitors] = useState<CanvasMonitor[] | null>(null)
  const [dirty, setDirty] = useState(false)
  const [note, setNote] = useState<{ text: string; tone: 'ok' | 'bad' } | null>(null)
  const dirtyRef = useRef(false)
  dirtyRef.current = dirty

  const load = useCallback(async (): Promise<void> => {
    const answer = await window.edgecross.getLayout()
    if ('error' in answer) {
      setError(answer.error)
      return
    }
    setError(null)
    setInfo(answer)
    // Changes from the other computer show at once, unless the user is editing here.
    if (!dirtyRef.current) setMonitors(placeMonitors(answer.devices, answer.placements))
  }, [])

  useEffect(() => {
    void load()
    const timer = setInterval(() => void load(), REFRESH_MS)
    return () => clearInterval(timer)
  }, [load])

  if (error) {
    return (
      <Card title="Layout">
        <p role="alert">{error}</p>
      </Card>
    )
  }
  if (!info || !monitors) {
    return (
      <Card title="Layout">
        <p className="muted">Asking the engine for the monitors.</p>
      </Card>
    )
  }

  const change = (next: CanvasMonitor[]): void => {
    dirtyRef.current = true
    setMonitors(next)
    setDirty(true)
    setNote(null)
  }
  const save = (): void => {
    void window.edgecross.setLayout(toPlacements(monitors, info.placements)).then((answer) => {
      if (answer.error) {
        setNote({ text: answer.error, tone: 'bad' })
        return
      }
      dirtyRef.current = false
      setDirty(false)
      setNote({ text: 'Saved. The paired computers use it as soon as they are connected.', tone: 'ok' })
      void load()
    })
  }
  const undo = (): void => {
    dirtyRef.current = false
    setDirty(false)
    setNote(null)
    setMonitors(placeMonitors(info.devices, info.placements))
  }

  const away = info.devices.filter((device) => !device.here && device.monitors.length === 0)
  const links = crossings(monitors)
  const shown = info.devices.filter((device) => device.monitors.length > 0)
  return (
    <Card
      title="Drag the monitors to where they stand"
      aside={
        links.length > 0 ? (
          <StatusBadge tone="ok">{links.length === 1 ? '1 crossing' : `${links.length} crossings`}</StatusBadge>
        ) : (
          <StatusBadge tone="wait">No crossing yet</StatusBadge>
        )
      }
    >
      <Canvas monitors={monitors} onChange={change} />
      <ul className="layout-legend" aria-label="Computers">
        {shown.map((device) => (
          <li key={device.name} data-device-index={info.devices.indexOf(device) % 4}>
            <span className="layout-swatch" aria-hidden />
            {device.name}
            {device.here ? ' (this computer)' : device.connected ? ' (connected)' : ''}
          </li>
        ))}
      </ul>
      {links.length === 0 && shown.length > 1 ? (
        <p className="muted">
          Push a monitor of one computer against a monitor of the other. The pointer crosses where they touch.
        </p>
      ) : null}
      {away.map((device) => (
        <p key={device.name} className="muted">
          {`${device.name} has not been connected yet, so its monitors are not known. They appear once it connects.`}
        </p>
      ))}
      {note ? (
        <p className="layout-note" data-tone={note.tone} role={note.tone === 'bad' ? 'alert' : 'status'}>
          {note.text}
        </p>
      ) : (
        <EditedLine info={info} />
      )}
      <div className="layout-actions">
        <Button onClick={undo} disabled={!dirty}>
          Undo changes
        </Button>
        <Button variant="primary" onClick={save} disabled={!dirty}>
          Save
        </Button>
      </div>
    </Card>
  )
}

function EditedLine({ info }: { info: LayoutInfo }): React.JSX.Element {
  if (info.editedAt === null) {
    return <p className="muted">Not saved yet: the computers do not cross until the layout is saved.</p>
  }
  const when = new Date(info.editedAt).toLocaleString()
  return <p className="muted">{`Last changed on ${info.editedBy ?? 'a paired computer'}, ${when}.`}</p>
}

interface Drag {
  key: string
  pointer: number
  /** Where on the monitor it was grabbed, in millimetres from its corner. */
  grabX: number
  grabY: number
  /** Where it was before, to go back to if it is dropped on another monitor. */
  startX: number
  startY: number
}

function Canvas({
  monitors,
  onChange
}: {
  monitors: CanvasMonitor[]
  onChange: (next: CanvasMonitor[]) => void
}): React.JSX.Element {
  const svg = useRef<SVGSVGElement>(null)
  const [drag, setDrag] = useState<Drag | null>(null)
  // The view stays put while dragging, so that the monitor does not run away from the pointer.
  const [frozenView, setFrozenView] = useState<string | null>(null)
  const view = useMemo(() => {
    const bounds = boundsOf(monitors) ?? { x: 0, y: 0, width: 600, height: 340 }
    return [bounds.x - MARGIN_MM, bounds.y - MARGIN_MM, bounds.width + 2 * MARGIN_MM, bounds.height + 2 * MARGIN_MM]
      .map((n) => Math.round(n))
      .join(' ')
  }, [monitors])

  const toCanvas = (event: PointerEvent): { x: number; y: number } => {
    const matrix = svg.current?.getScreenCTM?.()
    if (!matrix) return { x: event.clientX, y: event.clientY }
    const point = new DOMPoint(event.clientX, event.clientY).matrixTransform(matrix.inverse())
    return { x: point.x, y: point.y }
  }

  const move = (key: string, to: { x: number; y: number }, snapping: boolean): CanvasMonitor[] =>
    monitors.map((m) => {
      if (m.key !== key) return m
      const moved = { ...m, ...to }
      return snapping ? { ...moved, ...snap(moved, monitors) } : moved
    })

  const grab = (monitor: CanvasMonitor) => (event: PointerEvent<SVGGElement>) => {
    if (event.button !== 0) return
    event.currentTarget.setPointerCapture?.(event.pointerId)
    const at = toCanvas(event)
    setFrozenView(view)
    setDrag({
      key: monitor.key,
      pointer: event.pointerId,
      grabX: at.x - monitor.x,
      grabY: at.y - monitor.y,
      startX: monitor.x,
      startY: monitor.y
    })
  }
  const pull = (event: PointerEvent<SVGGElement>): void => {
    if (!drag || event.pointerId !== drag.pointer) return
    const at = toCanvas(event)
    // Alt places freely, without snapping.
    onChange(move(drag.key, { x: at.x - drag.grabX, y: at.y - drag.grabY }, !event.altKey))
  }
  const drop = (event: PointerEvent<SVGGElement>): void => {
    if (!drag || event.pointerId !== drag.pointer) return
    const dropped = monitors.find((m) => m.key === drag.key)
    if (dropped && overlapsAny(dropped, monitors)) {
      onChange(move(drag.key, { x: drag.startX, y: drag.startY }, false))
    }
    setDrag(null)
    setFrozenView(null)
  }
  const nudge = (monitor: CanvasMonitor) => (event: KeyboardEvent<SVGGElement>) => {
    const step = event.shiftKey ? 1 : KEY_STEP_MM
    const deltas: Record<string, [number, number]> = {
      ArrowLeft: [-step, 0],
      ArrowRight: [step, 0],
      ArrowUp: [0, -step],
      ArrowDown: [0, step]
    }
    const delta = deltas[event.key]
    if (!delta) return
    event.preventDefault()
    const next = move(monitor.key, { x: monitor.x + delta[0], y: monitor.y + delta[1] }, false)
    const moved = next.find((m) => m.key === monitor.key)
    if (moved && !overlapsAny(moved, next)) onChange(next)
  }

  const links = crossings(monitors)
  return (
    <div className="layout-canvas" data-dragging={drag ? true : undefined}>
      <svg ref={svg} viewBox={frozenView ?? view} role="group" aria-label="Monitor layout">
        {monitors.map((monitor) => {
          const fontSize = Math.max(14, Math.min(monitor.width, monitor.height) / 9)
          return (
            <g
              key={monitor.key}
              className="layout-monitor"
              data-device-index={monitor.deviceIndex % 4}
              data-dragged={drag?.key === monitor.key ? true : undefined}
              tabIndex={0}
              role="button"
              aria-label={`${monitor.monitor} of ${monitor.device}, ${Math.round(monitor.width)} by ${Math.round(
                monitor.height
              )} millimetres. Arrow keys move it.`}
              onPointerDown={grab(monitor)}
              onPointerMove={pull}
              onPointerUp={drop}
              onPointerCancel={drop}
              onKeyDown={nudge(monitor)}
            >
              <rect x={monitor.x} y={monitor.y} width={monitor.width} height={monitor.height} rx={8} />
              <text
                x={monitor.x + monitor.width / 2}
                y={monitor.y + monitor.height / 2 - fontSize * 0.3}
                fontSize={fontSize}
              >
                {monitor.device}
              </text>
              <text
                className="layout-monitor-name"
                x={monitor.x + monitor.width / 2}
                y={monitor.y + monitor.height / 2 + fontSize}
                fontSize={fontSize * 0.75}
              >
                {monitor.monitor}
              </text>
            </g>
          )
        })}
        {links.map((link) => (
          <line
            key={link.key}
            className="layout-crossing"
            x1={link.x1}
            y1={link.y1}
            x2={link.x2}
            y2={link.y2}
            data-testid="crossing"
          />
        ))}
      </svg>
    </div>
  )
}
