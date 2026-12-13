import { describe, expect, it } from 'vitest'
import { LineDecoder } from './line-decoder'

describe('LineDecoder', () => {
  it('returns nothing until a newline arrives', () => {
    expect(new LineDecoder().push('hello')).toEqual([])
  })

  it('joins a line split across chunks', () => {
    const decoder = new LineDecoder()
    decoder.push('hel')
    expect(decoder.push('lo\n')).toEqual(['hello'])
  })

  it('splits several lines in one chunk and keeps the remainder', () => {
    const decoder = new LineDecoder()
    expect(decoder.push('a\nb\nc')).toEqual(['a', 'b'])
    expect(decoder.push('\n')).toEqual(['c'])
  })

  it('strips a carriage return before the newline', () => {
    expect(new LineDecoder().push('a\r\n')).toEqual(['a'])
  })
})
