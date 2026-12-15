import { useCallback, useEffect, useId, useRef, useState } from 'react'
import type { SettingsChanges, SettingsDevice, SettingsInfo } from '@shared/engine-status'
import type { DiagnosticsAnswer } from '@shared/diagnostics'
import { themeChoices, type ThemeChoice } from '@shared/theme'
import { Button } from '../components/Button'
import { Card } from '../components/Card'
import { ChoiceGroup } from '../components/ChoiceGroup'
import { StatusBadge } from '../components/StatusBadge'
import { TextField } from '../components/TextField'
import type { Theme } from '../hooks'
import './SettingsScreen.css'

const themeLabels: Record<ThemeChoice, string> = { system: 'Same as system', light: 'Light', dark: 'Dark' }
const themeOptions = themeChoices.map((value) => ({ value, label: themeLabels[value] }))

/** How long a slider rests before its value is saved. */
const saveDelay = 400

interface SettingsScreenProps {
  theme: Theme
  /** Shows the first-run setup again. */
  onRunSetup?: () => void
}

export function SettingsScreen({ theme, onRunSetup }: SettingsScreenProps): React.JSX.Element {
  return (
    <>
      <EngineSettings />
      <Diagnostics />
      {onRunSetup ? (
        <Card title="Setup">
          <p className="settings-note">
            Walks through the system prompts and pairing again, as the first time EdgeCross opened.
          </p>
          <Button onClick={onRunSetup}>Run the setup again</Button>
        </Card>
      ) : null}
      <Card title="Appearance">
        <ChoiceGroup label="Theme" options={themeOptions} value={theme.choice} onChange={theme.choose} />
        {theme.notSaved ? (
          <div role="alert">
            <StatusBadge tone="bad">This could not be saved, so it only lasts until you close the window.</StatusBadge>
          </div>
        ) : null}
      </Card>
    </>
  )
}

/** The options the engine keeps in link.json (docs/settings.md). */
function EngineSettings(): React.JSX.Element {
  const [settings, setSettings] = useState<SettingsInfo | null>(null)
  const [loadError, setLoadError] = useState<string | null>(null)
  const [saveError, setSaveError] = useState<string | null>(null)

  const load = useCallback(async (): Promise<void> => {
    const answer = await window.edgecross.getSettings()
    if ('error' in answer) {
      setLoadError(answer.error)
    } else {
      setLoadError(null)
      setSettings(answer)
    }
  }, [])
  useEffect(() => {
    void load()
  }, [load])

  /** Saves the changes; on an error the screen shows what the engine kept. */
  const save = useCallback(
    async (changes: SettingsChanges): Promise<string | null> => {
      const answer = await window.edgecross.setSettings(changes)
      const error = answer.error ?? null
      setSaveError(error)
      await load()
      return error
    },
    [load]
  )

  const problem = saveError ?? settings?.problem
  if (!settings) {
    return (
      <Card title="Switching">
        {loadError ? (
          <div role="alert">
            <StatusBadge tone="bad">{loadError}</StatusBadge>
          </div>
        ) : (
          <p className="settings-note">Reading the settings…</p>
        )}
      </Card>
    )
  }
  return (
    <>
      {settings.controls ? (
        <SwitchingCard settings={settings} save={save} />
      ) : (
        <Card title="Switching">
          <p className="settings-note">
            The pointer, hotkeys and speeds are set on the computer with the keyboard and mouse.
          </p>
        </Card>
      )}
      <Card title="Clipboard">
        <label className="settings-check">
          <input
            type="checkbox"
            checked={settings.shareClipboard}
            onChange={(event) => void save({ shareClipboard: event.target.checked })}
          />
          <span>Share the clipboard with the other computer</span>
        </label>
        <p className="settings-note">
          Text and pictures up to 10 MB go to the computer the pointer moves to. Passwords from password managers
          stay here.
        </p>
      </Card>
      <Card title="Start">
        {settings.autostart === null ? (
          <p className="settings-note">EdgeCross cannot tell whether it starts when you sign in.</p>
        ) : (
          <label className="settings-check">
            <input
              type="checkbox"
              checked={settings.autostart}
              onChange={(event) => void save({ autostart: event.target.checked })}
            />
            <span>Start EdgeCross when I sign in</span>
          </label>
        )}
      </Card>
      {problem ? (
        <div role="alert" className="settings-alert">
          <StatusBadge tone="bad">{problem}</StatusBadge>
        </div>
      ) : null}
    </>
  )
}

interface SwitchingCardProps {
  settings: SettingsInfo
  save: (changes: SettingsChanges) => Promise<string | null>
}

function SwitchingCard({ settings, save }: SwitchingCardProps): React.JSX.Element {
  const lockKeys = settings.lockKeys.map((value) => ({ value, label: value === 'none' ? 'None' : value }))
  const others = settings.devices.filter((device) => !device.here)
  return (
    <Card title="Switching">
      <Slider
        label="Dead corner"
        hint="The pointer does not cross this close to a corner, so the corner stays easy to reach."
        min={0}
        max={settings.limits.deadCorner}
        step={1}
        value={settings.deadCorner}
        format={(value) => `${value} px`}
        onSave={(value) => void save({ deadCorner: value })}
      />
      <ChoiceGroup
        label="Lock key: keeps the pointer on the computer it is on"
        options={lockKeys}
        value={settings.lockKey}
        onChange={(lockKey) => void save({ lockKey })}
      />
      <div className="settings-devices">
        {settings.devices.map((device) => (
          <HotkeyField key={device.name} device={device} save={save} />
        ))}
      </div>
      {others.map((device) => (
        <Slider
          key={device.name}
          label={`Pointer speed on ${device.name}`}
          min={settings.limits.minSpeed}
          max={settings.limits.maxSpeed}
          step={0.05}
          value={device.speed ?? 1}
          format={(value) => `${value.toFixed(2)}×`}
          onSave={(value) => void save({ speeds: { [device.name]: value } })}
        />
      ))}
    </Card>
  )
}

interface HotkeyFieldProps {
  device: SettingsDevice
  save: (changes: SettingsChanges) => Promise<string | null>
}

/** Saves when it loses focus or on Enter, and shows the engine's sentence if the hotkey is wrong. */
function HotkeyField({ device, save }: HotkeyFieldProps): React.JSX.Element {
  const [text, setText] = useState(device.hotkey ?? '')
  const [error, setError] = useState<string | undefined>()
  useEffect(() => setText(device.hotkey ?? ''), [device.hotkey])
  const commit = async (): Promise<void> => {
    const hotkey = text.trim() === '' ? null : text.trim()
    if (hotkey === device.hotkey) return
    const problem = await save({ hotkeys: { [device.name]: hotkey } })
    setError(problem ?? undefined)
  }
  return (
    <TextField
      label={device.here ? `Hotkey for this computer (${device.name})` : `Hotkey for ${device.name}`}
      hint="Such as Ctrl+Alt+1. Leave it empty for none."
      error={error}
      value={text}
      placeholder="None"
      onChange={(event) => setText(event.target.value)}
      onBlur={() => void commit()}
      onKeyDown={(event) => {
        if (event.key === 'Enter') void commit()
      }}
    />
  )
}

interface SliderProps {
  label: string
  hint?: string
  min: number
  max: number
  step: number
  value: number
  format: (value: number) => string
  onSave: (value: number) => void
}

/** A range that saves once it rests, not on every step. */
function Slider({ label, hint, min, max, step, value, format, onSave }: SliderProps): React.JSX.Element {
  const id = useId()
  const [current, setCurrent] = useState(value)
  const timer = useRef<ReturnType<typeof setTimeout> | undefined>(undefined)
  useEffect(() => setCurrent(value), [value])
  useEffect(() => () => clearTimeout(timer.current), [])
  const change = (next: number): void => {
    setCurrent(next)
    clearTimeout(timer.current)
    timer.current = setTimeout(() => onSave(next), saveDelay)
  }
  return (
    <div className="settings-slider">
      <span className="settings-slider-label">
        <label htmlFor={id}>{label}</label>
        <output htmlFor={id}>{format(current)}</output>
      </span>
      <input
        id={id}
        type="range"
        min={min}
        max={max}
        step={step}
        value={current}
        aria-valuetext={format(current)}
        aria-describedby={hint ? `${id}-hint` : undefined}
        onChange={(event) => change(Number(event.target.value))}
      />
      {hint ? (
        <span id={`${id}-hint`} className="settings-note">
          {hint}
        </span>
      ) : null}
    </div>
  )
}

/** "Export diagnostics": logs, versions and settings without names, for a bug report. */
function Diagnostics(): React.JSX.Element {
  const [busy, setBusy] = useState(false)
  const [answer, setAnswer] = useState<DiagnosticsAnswer | null>(null)
  const exportThem = async (): Promise<void> => {
    setBusy(true)
    try {
      setAnswer(await window.edgecross.exportDiagnostics())
    } finally {
      setBusy(false)
    }
  }
  return (
    <Card title="Diagnostics">
      <p className="settings-note">
        EdgeCross keeps a short log on this computer: connections, switches and errors, never your keys or the
        clipboard. Nothing is sent anywhere. For a bug report, export it with the versions and settings, without
        the names of your computers or their addresses, and attach the file.
      </p>
      <Button onClick={() => void exportThem()} disabled={busy}>
        {busy ? 'Exporting…' : 'Export diagnostics…'}
      </Button>
      {answer && 'path' in answer ? (
        <div role="status">
          <StatusBadge tone="ok">{`Saved to ${answer.path}`}</StatusBadge>
        </div>
      ) : null}
      {answer && 'error' in answer ? (
        <div role="alert">
          <StatusBadge tone="bad">{answer.error}</StatusBadge>
        </div>
      ) : null}
    </Card>
  )
}
