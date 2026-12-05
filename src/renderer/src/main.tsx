import { createRoot } from 'react-dom/client'
import './styles.css'
import App from './App'
import { applySettings, readSettings } from './state/settings'

applySettings(readSettings())

createRoot(document.getElementById('root')!).render(<App />)
