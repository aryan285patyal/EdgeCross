// The theme the user chose. Shared by the main process, preload and renderer.

export const themeChoices = ['system', 'light', 'dark'] as const

/** 'system' follows the setting of Windows or Ubuntu. */
export type ThemeChoice = (typeof themeChoices)[number]

/** The color --desk of tokens.css, for the window while the page is not painted. */
export const deskColor = { light: '#d9dde3', dark: '#1e2026' }

export function isThemeChoice(value: unknown): value is ThemeChoice {
  return themeChoices.some((choice) => choice === value)
}
