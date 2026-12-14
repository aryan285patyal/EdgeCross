// The theme the user chose. Shared by the main process, preload and renderer.

export const themeChoices = ['system', 'light', 'dark'] as const

/** 'system' follows the setting of Windows or Ubuntu. */
export type ThemeChoice = (typeof themeChoices)[number]

export function isThemeChoice(value: unknown): value is ThemeChoice {
  return themeChoices.some((choice) => choice === value)
}
