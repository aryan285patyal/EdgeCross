import { useEffect, useState } from 'react'
import type { EngineSnapshot } from '@shared/engine-status'
import type { ThemeChoice } from '@shared/theme'

/** A value of the main process: null until it has arrived, then always the newest. */
function useMainProcessValue<T>(
  get: () => Promise<T>,
  subscribe: (listener: (value: T) => void) => () => void
): T | null {
  const [value, setValue] = useState<T | null>(null)
  useEffect(() => {
    let firstIsCurrent = true // until an update overtakes it
    const unsubscribe = subscribe((next) => {
      firstIsCurrent = false
      setValue(next)
    })
    void get().then((first) => {
      if (firstIsCurrent) setValue(first)
    })
    return () => {
      firstIsCurrent = false
      unsubscribe()
    }
  }, [get, subscribe])
  return value
}

export function useEngineSnapshot(): EngineSnapshot | null {
  return useMainProcessValue(window.edgecross.getEngineSnapshot, window.edgecross.onEngineSnapshot)
}

export function useWindowMaximized(): boolean {
  return useMainProcessValue(window.edgecross.isWindowMaximized, window.edgecross.onWindowMaximized) ?? false
}

/** The chosen theme, null until it is known, and a function that changes it. */
export function useTheme(): [ThemeChoice | null, (theme: ThemeChoice) => void] {
  const [theme, setTheme] = useState<ThemeChoice | null>(null)
  useEffect(() => {
    void window.edgecross.getTheme().then(setTheme)
  }, [])
  const change = (next: ThemeChoice): void => {
    setTheme(next)
    void window.edgecross.setTheme(next)
  }
  return [theme, change]
}
