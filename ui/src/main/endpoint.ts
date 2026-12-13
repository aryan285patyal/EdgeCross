// Where the engine's local API listens. Must match engine/ipc/src/endpoint.cpp
// exactly (see docs/ipc.md); the test cases are mirrored on both sides.
import { userInfo } from 'node:os'

/** Keeps ASCII letters, digits, '.', '_' and '-'; every other UTF-16 code unit becomes '_'. */
export function sanitizeUserName(name: string): string {
  let out = ''
  for (let i = 0; i < name.length; i++) {
    const c = name[i] as string
    out += /[A-Za-z0-9._-]/.test(c) ? c : '_'
  }
  return out
}

export function windowsEndpoint(userName: string): string {
  return `\\\\.\\pipe\\edgecross-engine-${sanitizeUserName(userName)}`
}

export function linuxEndpoint(runtimeDir: string | undefined, uid: number): string {
  return runtimeDir ? `${runtimeDir}/edgecross/engine.sock` : `/tmp/edgecross-${uid}/engine.sock`
}

/** The endpoint for the current user, unless EDGECROSS_ENDPOINT overrides it. */
export function defaultEndpoint(env: NodeJS.ProcessEnv = process.env): string {
  if (env.EDGECROSS_ENDPOINT) return env.EDGECROSS_ENDPOINT
  const user = userInfo()
  return process.platform === 'win32'
    ? windowsEndpoint(user.username)
    : linuxEndpoint(env.XDG_RUNTIME_DIR, user.uid)
}
