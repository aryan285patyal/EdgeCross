import { useEffect, useState } from 'react'
import type { EngineSnapshot, NearbyAnswer } from '@shared/engine-status'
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

export interface Theme {
  choice: ThemeChoice
  /** Whether the choice will be forgotten when the app closes. */
  notSaved: boolean
  choose: (choice: ThemeChoice) => void
}

/** The theme, or null until it is known. */
export function useTheme(): Theme | null {
  const [choice, setChoice] = useState<ThemeChoice | null>(null)
  const [notSaved, setNotSaved] = useState(false)
  useEffect(() => {
    void window.edgecross.getTheme().then(setChoice)
  }, [])
  if (choice === null) return null
  const choose = (next: ThemeChoice): void => {
    setChoice(next)
    window.edgecross.setTheme(next).then(
      () => setNotSaved(false),
      () => setNotSaved(true)
    )
  }
  return { choice, notSaved, choose }
}

const NEARBY_POLL_MS = 2000

/** The computers found on the network, asked for every 2 seconds while `active`; null until the first answer. */
export function useNearbyDevices(active: boolean): NearbyAnswer | null {
  const [answer, setAnswer] = useState<NearbyAnswer | null>(null)
  useEffect(() => {
    if (!active) return
    let current = true
    const ask = (): void => {
      void window.edgecross.nearbyDevices().then((next) => {
        if (current) setAnswer(next)
      })
    }
    ask()
    const timer = setInterval(ask, NEARBY_POLL_MS)
    return () => {
      current = false
      clearInterval(timer)
    }
  }, [active])
  return answer
}

export interface Setup {
  /** Whether the first-run setup is on screen. */
  shown: boolean
  /** Ends it for good: it was finished or skipped. */
  finish: () => void
  /** Leaves it for another screen; it comes back the next time the app opens. */
  leave: () => void
  /** Shows it again, from Settings. */
  run: () => void
}

/**
 * The first-run setup (docs/first-run.md): shown until it is finished, except
 * when the engine is already paired, as after an update.
 */
export function useSetup(snapshot: EngineSnapshot | null): Setup {
  const [done, setDone] = useState<boolean | null>(null)
  const [shown, setShown] = useState<boolean | null>(null)
  useEffect(() => {
    void window.edgecross.isSetupDone().then(setDone)
  }, [])
  useEffect(() => {
    if (shown !== null || done === null) return
    if (done) {
      setShown(false)
      return
    }
    const status = snapshot?.status
    if (!status || status.state === 'connecting') return // decide once the engine answered
    if (status.state === 'connected' && status.setUp) {
      void window.edgecross.setSetupDone(true)
      setShown(false)
    } else {
      setShown(true)
    }
  }, [done, shown, snapshot])
  return {
    shown: shown === true,
    finish: () => {
      void window.edgecross.setSetupDone(true)
      setShown(false)
    },
    leave: () => setShown(false),
    run: () => {
      void window.edgecross.setSetupDone(false)
      setShown(true)
    }
  }
}
