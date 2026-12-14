import { ReactiveComponent, mount } from '@geastack/core'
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
      <div class="stage" click={this.toggleHud}>
        {this.hudVisible ? (
          <div class="hud">
            <span class="eyebrow">UCHIHA ITACHI · MANGEKYOU SHARINGAN</span>
            <span class="clock">{this.clock}</span>
            <span class="hint">ESC çıkış · M ses · SPACE duraklat · F tam ekran · tıkla HUD gizle</span>
          </div>
        ) : null}
      </div>
    )
  }
}

mount(App)
