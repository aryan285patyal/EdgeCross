/** "Export diagnostics" (docs/diagnostics.md). */

/** What the page learns: where the file went, that the user canceled, or why it failed. */
export type DiagnosticsAnswer = { path: string } | { canceled: true } | { error: string }

/** Such as edgecross-diagnostics-2026-12-15.json, in local time. */
export function diagnosticsFileName(now: Date): string {
  const two = (value: number): string => String(value).padStart(2, '0')
  return `edgecross-diagnostics-${now.getFullYear()}-${two(now.getMonth() + 1)}-${two(now.getDate())}.json`
}

/** The engine's bundle with the versions of this app added, as the file to save. */
export function diagnosticsFile(bundle: Record<string, unknown>, versions: Record<string, string>): string {
  return JSON.stringify({ ...bundle, ui: versions }, null, 2) + '\n'
}
