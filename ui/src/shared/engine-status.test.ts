import { describe, expect, it } from 'vitest'
import { parseDevices, parseLink, parseNearby, parsePairing, parseProblem } from './engine-status'

const problem = {
  kind: 'update-this-device',
  device: 'this',
  title: 'Update EdgeCross on this PC',
  details: 'Ubuntu has a newer EdgeCross.',
  fix: { label: 'Get the update', action: 'open-link', link: 'https://github.com/aryan285patyal/EdgeCross/releases' }
}

describe('parseProblem', () => {
  it('reads a problem from the engine', () => {
    expect(parseProblem(problem)).toEqual(problem)
  })

  it('keeps no link for a fix that opens none', () => {
    const fix = { label: 'Try again', action: 'try-again', link: 'https://example.com' }
    expect(parseProblem({ ...problem, fix })?.fix).toEqual({ label: 'Try again', action: 'try-again' })
  })

  it.each([
    ['nothing', null],
    ['a string', 'broken'],
    ['an unknown device', { ...problem, device: 'phone' }],
    ['an unknown fix', { ...problem, fix: { label: 'Do it', action: 'format-disk' } }],
    ['a link fix without a link', { ...problem, fix: { label: 'Open', action: 'open-link' } }],
    ['no title', { ...problem, title: 3 }]
  ])('ignores %s', (_name, value) => {
    expect(parseProblem(value)).toBeNull()
  })
})

describe('parseLink', () => {
  it('reads the phase and the other device', () => {
    expect(parseLink({ phase: 'controlling', peer: 'Ubuntu' })).toEqual({ phase: 'controlling', peer: 'Ubuntu' })
    expect(parseLink({ phase: 'disconnected' })).toEqual({ phase: 'disconnected' })
  })

  it('ignores an unknown phase', () => {
    expect(parseLink({ phase: 'dancing' })).toBeUndefined()
    expect(parseLink(undefined)).toBeUndefined()
  })
})

describe('parsePairing', () => {
  it('reads what the engine says', () => {
    expect(parsePairing({ state: 'showing', code: '123 456', message: 'Enter this new code.' })).toEqual({
      state: 'showing',
      code: '123 456',
      message: 'Enter this new code.'
    })
    expect(parsePairing({ state: 'paired', device: 'Ubuntu', code: 7 })).toEqual({ state: 'paired', device: 'Ubuntu' })
  })

  it.each([null, {}, { state: 'dancing' }])('ignores %j', (value) => {
    expect(parsePairing(value)).toBeUndefined()
  })
})

describe('parseDevices', () => {
  it('reads the list and leaves out what makes no sense', () => {
    expect(
      parseDevices({
        devices: [
          { id: 'a1', name: 'Ubuntu', address: '10.0.0.2:24850' },
          { id: 'b2', name: 'Laptop' },
          { name: 'no id' },
          'junk'
        ]
      })
    ).toEqual([
      { id: 'a1', name: 'Ubuntu', address: '10.0.0.2:24850' },
      { id: 'b2', name: 'Laptop' }
    ])
  })

  it('has no devices without a list', () => {
    expect(parseDevices(null)).toEqual([])
  })
})

describe('parseDevices with the link', () => {
  it('reads whether a device is connected and its latency', () => {
    expect(
      parseDevices({
        devices: [
          { id: 'a1', name: 'Ubuntu', connected: true, latencyMs: 1.5 },
          { id: 'b2', name: 'Laptop', connected: false, latencyMs: null },
          { id: 'c3', name: 'Odd', connected: 'yes', latencyMs: 'fast' }
        ]
      })
    ).toEqual([
      { id: 'a1', name: 'Ubuntu', connected: true, latencyMs: 1.5 },
      { id: 'b2', name: 'Laptop', connected: false, latencyMs: null },
      { id: 'c3', name: 'Odd' }
    ])
  })
})

describe('parseNearby', () => {
  it('reads the computers found and leaves out what makes no sense', () => {
    expect(
      parseNearby({
        devices: [
          {
            id: 'n1',
            name: 'Ubuntu',
            ip: '192.168.1.30',
            address: '192.168.1.30:24850',
            paired: false,
            compatible: true,
            appVersion: '0.3.0'
          },
          { id: 'n2', name: 'Bare', ip: '192.168.1.31' },
          { id: 'n3', name: 'No address' },
          'junk'
        ],
        error: null
      })
    ).toEqual({
      devices: [
        {
          id: 'n1',
          name: 'Ubuntu',
          ip: '192.168.1.30',
          address: '192.168.1.30:24850',
          paired: false,
          compatible: true,
          appVersion: '0.3.0'
        },
        { id: 'n2', name: 'Bare', ip: '192.168.1.31', paired: false, compatible: true, appVersion: '' }
      ]
    })
  })

  it('passes on why the engine cannot look', () => {
    expect(parseNearby({ devices: [], error: 'no network' })).toEqual({ devices: [], error: 'no network' })
    expect(parseNearby('junk').devices).toEqual([])
  })
})
