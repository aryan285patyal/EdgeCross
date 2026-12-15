import { deskColor } from '@shared/theme'
import { describe, expect, it } from 'vitest'
import css from './tokens.css?raw'

// Checks that text stays readable in both themes (WCAG 2.1 AA).

function color(name: string, theme: 'light' | 'dark'): string {
  const match = css.match(new RegExp(`--${name}: light-dark\\((#[0-9a-f]{6}), (#[0-9a-f]{6})\\);`))
  if (!match) throw new Error(`tokens.css has no color --${name}`)
  return match[theme === 'light' ? 1 : 2] as string
}

function luminance(hex: string): number {
  const [r, g, b] = [1, 3, 5].map((start) => {
    const value = parseInt(hex.slice(start, start + 2), 16) / 255
    return value <= 0.04045 ? value / 12.92 : ((value + 0.055) / 1.055) ** 2.4
  }) as [number, number, number]
  return 0.2126 * r + 0.7152 * g + 0.0722 * b
}

function contrast(a: string, b: string): number {
  const [low, high] = [luminance(a), luminance(b)].sort((x, y) => x - y) as [number, number]
  return (high + 0.05) / (low + 0.05)
}

const text = 4.5
const shape = 3 // borders of controls, status dots, focus rings
const pairs: [string, string, number][] = [
  ...['desk', 'panel', 'card'].flatMap((surface): [string, string, number][] => [
    ['ink', surface, text],
    ['muted', surface, text],
    ['accent', surface, shape],
    ['ok', surface, shape],
    ['wait', surface, shape],
    ['bad', surface, shape]
  ]),
  ['ink', 'key', text],
  ['on-accent', 'accent', text],
  ['on-bad', 'bad', text],
  ['bad', 'card', text],
  ['bad', 'panel', text], // a fix that failed, in the problem window
  ['ink', 'field', text],
  ['muted', 'field', text],
  ...['panel', 'card', 'field'].map((surface): [string, string, number] => ['control-line', surface, shape]),
  ['accent', 'field', shape],
  ['bad', 'field', shape]
]

describe.each(['light', 'dark'] as const)('%s theme', (theme) => {
  it.each(pairs)('%s on %s has a contrast of at least %s', (front, back, minimum) => {
    expect(contrast(color(front, theme), color(back, theme))).toBeGreaterThanOrEqual(minimum)
  })

  it('has the same desk color in the main process', () => {
    expect(deskColor[theme]).toBe(color('desk', theme))
  })
})
