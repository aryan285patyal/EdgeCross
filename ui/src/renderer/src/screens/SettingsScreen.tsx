import type { ThemeChoice } from '@shared/theme'
import { Card } from '../components/Card'
import { ChoiceGroup } from '../components/ChoiceGroup'

const themeOptions: { value: ThemeChoice; label: string }[] = [
  { value: 'system', label: 'Same as system' },
  { value: 'light', label: 'Light' },
  { value: 'dark', label: 'Dark' }
]

interface SettingsScreenProps {
  theme: ThemeChoice
  onThemeChange: (theme: ThemeChoice) => void
}

export function SettingsScreen({ theme, onThemeChange }: SettingsScreenProps): React.JSX.Element {
  return (
    <Card title="Appearance">
      <ChoiceGroup label="Theme" options={themeOptions} value={theme} onChange={onThemeChange} />
    </Card>
  )
}
