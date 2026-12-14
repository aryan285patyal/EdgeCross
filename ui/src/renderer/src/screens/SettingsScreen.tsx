import { themeChoices, type ThemeChoice } from '@shared/theme'
import { Card } from '../components/Card'
import { ChoiceGroup } from '../components/ChoiceGroup'
import { StatusBadge } from '../components/StatusBadge'
import type { Theme } from '../hooks'

const themeLabels: Record<ThemeChoice, string> = { system: 'Same as system', light: 'Light', dark: 'Dark' }
const themeOptions = themeChoices.map((value) => ({ value, label: themeLabels[value] }))

export function SettingsScreen({ theme }: { theme: Theme }): React.JSX.Element {
  return (
    <Card title="Appearance">
      <ChoiceGroup label="Theme" options={themeOptions} value={theme.choice} onChange={theme.choose} />
      {theme.notSaved ? (
        <div role="alert">
          <StatusBadge tone="bad">This could not be saved, so it only lasts until you close the window.</StatusBadge>
        </div>
      ) : null}
    </Card>
  )
}
