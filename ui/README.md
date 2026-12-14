# ui

The desktop app: React and TypeScript in Electron. It shows and changes what the
[engine](../engine) does, and can be closed without stopping it.

```
src/main/       Electron's main process: the window, the theme, the connection to the engine
src/preload/    the few functions the page may call (window.edgecross)
src/shared/     types that all of them use
src/renderer/   the page
tests/          tests with the real engine, and with the real window
```

How to build and test it is in the main [README](../README.md#ui).

## How it looks

The app looks the same on every OS. So it brings its own fonts and draws its own
title bar, and never uses the controls of the OS.

Two ideas hold the design together. **Touching means connected**: in a layout,
the cursor crosses between monitors that touch, so the current navigation item
also touches the content panel. And **buttons are keycaps**: they have a side,
and go down when pressed.

- **Colors, text sizes, corners and shadows** are in `styles/tokens.css`, each color with
  its light and its dark value. Use these, never a color of your own.
  `tokens.test.ts` checks that they stay readable (WCAG AA): add a pair there
  when you put a color on a new background.
- **Accent blue** marks the one main action, the current choice, the keyboard
  focus, and the cursor and the edge it crosses. Nothing else.
- **The monospace font** is for things to type or compare exactly: addresses,
  codes and commands.
- **The theme** follows the OS until the user chooses one in Settings. The main
  process sets it for the whole window, so components never ask which one is on.

## Shared components

Screens are built from `src/renderer/src/components`. If one is missing
something, extend it there.

| Component | Use |
|-----------|-----|
| `Button` | `primary` for the one main action, `danger` to remove something, otherwise `secondary` |
| `Card` | One topic on a screen, with a title and optionally a status beside it |
| `TextField` | A labelled text input, with a hint or an error that says how to fix it |
| `ChoiceGroup` | One of a few options that are all visible |
| `Dialog` | Blocks the screens until it is answered, but not the title bar. Open for as long as it is rendered |
| `StatusBadge` | A state in words, with a colored dot: `ok`, `wait`, `bad` or `neutral` |
| `Icon` | All icons. New ones go on the same 20 x 20 grid |

## A new screen

Put it into `src/renderer/src/screens` and add its title to `screenTitles` in
`App.tsx`. `npm run typecheck` then names what is missing: its place in
`Screen`, also in `App.tsx`, and an icon with the same name in `Icon.tsx`.
