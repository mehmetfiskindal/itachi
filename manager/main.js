import App from './App.tsx'
import './style.css'

const app = new App()
app.load(await fetch('/api/catalog').then(r => r.json()))
app.choose('sailfish')
app.render(document.getElementById('app'))

// Refresh the library without replacing profile edits in progress.
let refreshing = false
async function refreshVideos() {
  if (app.busy || refreshing || document.hidden) return
  refreshing = true
  try {
    const response = await fetch('/api/catalog')
    if (!response.ok) return
    const data = await response.json()
    if (!app.busy) app.updateVideos(data.videos)
  } catch {
    // The next interval retries after a local server restart.
  } finally { refreshing = false }
}
window.addEventListener('focus', refreshVideos)
setInterval(refreshVideos, 4000)
