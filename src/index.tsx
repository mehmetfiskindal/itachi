import { ReactiveComponent, mount } from '@geastack/core'
import { background } from './background'
import './styles.css'

function pad2(n: number): string {
  return n < 10 ? `0${n}` : `${n}`
}

function formatClock(): string {
  const now = new Date()
  return `${pad2(now.getHours())}:${pad2(now.getMinutes())}`
}

export class App extends ReactiveComponent {
  clock = formatClock()
  hudVisible = true
  playing = true

  togglePlayback() {
    this.playing = !this.playing
  }
  private timerId: number = 0

  created() {
    this.timerId = setInterval(() => {
      this.clock = formatClock()
    }, 1000) as unknown as number
  }

  dispose() {
    if (this.timerId) {
      clearInterval(this.timerId)
      this.timerId = 0
    }
  }

  toggleHud() {
    this.hudVisible = !this.hudVisible
  }

  template() {
    return (
      <div class="stage">
        {background ? (
          <img class="background" src={background} fit="cover" playing={this.playing} loop="infinite" />
        ) : null}
        <div class="touch" click={() => this.toggleHud()} />
        {this.hudVisible ? (
          <div class="hud">
            <span class="eyebrow">LIVE WALLPAPER</span>
            <span class="clock">{this.clock}</span>
            {background ? (
              <span class="control" click={() => this.togglePlayback()}>{this.playing ? 'Duraklat' : 'Oynat'}</span>
            ) : (
              <span class="hint">ESC çıkış · M ses · SPACE duraklat · F tam ekran · tıkla HUD gizle</span>
            )}
          </div>
        ) : null}
      </div>
    )
  }
}

mount(App)
