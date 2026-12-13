import { describe, expect, it } from 'vitest'
import { linuxEndpoint, sanitizeUserName, windowsEndpoint } from './endpoint'

// Mirrors engine/ipc/tests/endpoint_test.cpp: the engine and the UI must
// compute exactly the same endpoint.
describe('endpoint', () => {
  it('keeps safe characters', () => {
    expect(sanitizeUserName('Aryan.P_1-x')).toBe('Aryan.P_1-x')
  })

  it('replaces unsafe characters with underscore', () => {
    expect(sanitizeUserName('John Smith\\x')).toBe('John_Smith_x')
  })

  it('replaces each non-ASCII UTF-16 code unit', () => {
    expect(sanitizeUserName('José')).toBe('Jos_')
    expect(sanitizeUserName('a\u{1F600}b')).toBe('a__b')
  })

  it('builds the Windows pipe name', () => {
    expect(windowsEndpoint('aryan')).toBe('\\\\.\\pipe\\edgecross-engine-aryan')
  })

  it('uses XDG_RUNTIME_DIR on Linux', () => {
    expect(linuxEndpoint('/run/user/1000', 1000)).toBe('/run/user/1000/edgecross/engine.sock')
  })

  it('falls back to /tmp with the uid on Linux', () => {
    expect(linuxEndpoint('', 1000)).toBe('/tmp/edgecross-1000/engine.sock')
    expect(linuxEndpoint(undefined, 1000)).toBe('/tmp/edgecross-1000/engine.sock')
  })
})
