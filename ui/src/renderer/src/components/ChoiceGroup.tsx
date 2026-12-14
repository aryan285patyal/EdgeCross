import { useId } from 'react'
import './ChoiceGroup.css'

interface ChoiceGroupProps<T extends string> {
  label: string
  options: readonly { value: T; label: string }[]
  value: T
  onChange: (value: T) => void
}

/** Picks one of a few options, all of them visible. */
export function ChoiceGroup<T extends string>({
  label,
  options,
  value,
  onChange
}: ChoiceGroupProps<T>): React.JSX.Element {
  const name = useId()
  return (
    <fieldset className="choice-group">
      <legend>{label}</legend>
      <div className="choices">
        {options.map((option) => (
          <label key={option.value}>
            <input
              type="radio"
              className="visually-hidden"
              name={name}
              checked={option.value === value}
              onChange={() => onChange(option.value)}
            />
            <span>{option.label}</span>
          </label>
        ))}
      </div>
    </fieldset>
  )
}
