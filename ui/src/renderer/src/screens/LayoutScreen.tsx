import { Card } from '../components/Card'
import { TouchingScreens } from '../components/TouchingScreens'
import './LayoutScreen.css'

export function LayoutScreen(): React.JSX.Element {
  return (
    <Card title="Monitors that touch are connected">
      <div className="layout-canvas">
        <TouchingScreens width={240} />
      </div>
      <p className="muted">
        You will arrange your monitors here, the way they stand on your desk. This version cannot do that yet, so the
        layout comes from the link file.
      </p>
    </Card>
  )
}
