/** Splits a text stream into newline-terminated lines (chunks may hold partial lines). */
export class LineDecoder {
  private pending = ''

  /** Characters buffered for an unfinished line. */
  get pendingLength(): number {
    return this.pending.length
  }

  push(chunk: string): string[] {
    this.pending += chunk
    const lines = this.pending.split('\n')
    this.pending = lines.pop() ?? ''
    return lines.map((line) => (line.endsWith('\r') ? line.slice(0, -1) : line))
  }
}
