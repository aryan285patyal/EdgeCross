import { StrictMode } from 'react'
import { createRoot } from 'react-dom/client'
import '@fontsource-variable/instrument-sans'
import '@fontsource-variable/jetbrains-mono'
import './styles/tokens.css'
import './styles/base.css'
import './frame.css'
import App from './App'
import { ProblemWindow } from './problem/ProblemWindow'

// The main process opens the problem window with this hash.
const page = window.location.hash === '#problem' ? <ProblemWindow /> : <App />

createRoot(document.getElementById('root') as HTMLElement).render(<StrictMode>{page}</StrictMode>)
