/** The steps of the first-run setup (docs/first-run.md), which differ by system. */
export type SetupStep = 'welcome' | 'network' | 'share' | 'pair' | 'done'

/**
 * Windows asks about the firewall before it can find Ubuntu, so that comes
 * before pairing. GNOME asks about remote control right after pairing, so
 * Ubuntu explains it first.
 */
export function setupSteps(platform: string): SetupStep[] {
  if (platform === 'win32') return ['welcome', 'network', 'pair', 'done']
  if (platform === 'linux') return ['welcome', 'share', 'pair', 'done']
  return ['welcome', 'pair', 'done']
}
