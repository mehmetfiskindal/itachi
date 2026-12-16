import { Component } from '@geajs/core'

type Profile = { target: string, sources: string[], width?: number, height?: number, fps?: number }
type Video = { name: string, bytes: number, version: string, width?: number, height?: number, duration?: number }
type Catalog = { revision: string, profiles: Record<string, Profile>, videos: Video[] }

const titles: Record<string, string> = { desktop: 'Masaüstü', sailfish: 'Sailfish 21:9', 'sailfish-fit': 'Sailfish Fit', 'sailfish-16-9': 'Sailfish 16:9' }
const size = (bytes: number) => (bytes / 1048576).toFixed(1).replace('.', ',') + ' MB'
function describe(video: Video) {
  const { width, height, duration } = video
  const orientation = !width || !height ? '' : width > height ? 'Yatay' : width < height ? 'Dikey' : 'Kare'
  const seconds = Math.round(duration || 0)
  const time = seconds ? Math.floor(seconds / 60) + ':' + String(seconds % 60).padStart(2, '0') : ''
  return {
    ...video,
    url: '/video?name=' + encodeURIComponent(video.name) + '&v=' + video.version,
    dimensions: orientation ? orientation + ' · ' + width + ' × ' + height : 'Boyut bilinmiyor',
    detail: [time, size(video.bytes)].filter(Boolean).join(' · ')
  }
}

export default class App extends Component {
  profiles: (Profile & { id: string, title: string, detail: string })[] = []
  videos: ReturnType<typeof describe>[] = []
  profileId = ''
  file = ''
  title = ''
  desktop = false
  creating = false
  width = 360
  height = 840
  fps = 12
  busy = false
  message = ''
  result = ''
  preview = ''
  revision = ''

  updateVideos(files: Video[]) {
    if (this.videos.length === files.length && files.every((v, i) =>
      this.videos[i].name === v.name && this.videos[i].version === v.version)) return
    this.videos = files.map(describe)
    const current = this.videos.find(v => v.name === this.file)
    if (this.file && this.preview !== current?.url) {
      this.pick(current?.name || '')
      if (!current) this.message = 'Seçili video kaldırıldı. Başka bir video seçin.'
    }
  }

  load(data: Catalog) {
    this.revision = data.revision
    this.updateVideos(data.videos)
    this.profiles = Object.entries(data.profiles).map(([id, p]) => ({
      ...p, id, title: titles[id] || id, detail: p.width ? p.width + ' × ' + p.height + ' px' : 'Orijinal boyut'
    }))
  }

  choose(id: string) {
    if (this.busy) return
    const p = this.profiles.find(item => item.id === id)
    this.creating = !p
    this.profileId = id
    this.title = p?.title || 'Yeni Sailfish profili'
    this.desktop = p?.target === 'desktop'
    this.width = p?.width || 360
    this.height = p?.height || 840
    this.fps = p?.fps || 12
    this.pick(p ? p.sources.find(name => this.videos.some(v => v.name === name)) || '' : this.file)
  }

  clearStatus() {
    this.result = ''
    this.message = ''
  }

  pick(file: string) {
    if (this.busy) return
    this.file = file
    this.preview = this.videos.find(v => v.name === file)?.url || ''
    this.clearStatus()
  }

  edit(key: 'profileId' | 'width' | 'height' | 'fps', value: string) {
    if (key === 'profileId') this.profileId = value
    else this[key] = Number(value)
    this.clearStatus()
  }

  async send(action: 'save' | 'prepare' | 'import', video?: File) {
    if (this.busy) return
    this.busy = true
    this.clearStatus()
    this.message = video ? 'Video ekleniyor…' : action === 'prepare' ? 'Çıktı hazırlanıyor…' : 'Kaydediliyor…'
    try {
      const endpoint = '/api/' + action + (video ? '?name=' + encodeURIComponent(video.name) : '')
      const response = await fetch(endpoint, {
        method: 'POST', headers: { 'X-Live-UI': '1' },
        body: video || JSON.stringify({ id: this.profileId, source: this.file, width: this.width, height: this.height,
          fps: this.fps, revision: this.revision, create: this.creating })
      })
      const data = await response.json()
      if (!response.ok) throw new Error(data.error)
      this.busy = false
      if (action === 'prepare') {
        this.result = '/output?name=' + encodeURIComponent(this.profileId)
        this.message = data.path + ' · ' + size(data.bytes)
      } else {
        this.load(data)
        if (video) this.pick(video.name)
        else this.choose(this.profileId)
        this.message = video ? 'Video eklendi.' : 'Profil kaydedildi.'
      }
    } catch (err) {
      this.message = err instanceof Error ? err.message : 'İşlem başarısız.'
    } finally { this.busy = false }
  }

  template() {
    return (
      <div class="app">
        <header><div class="logo"><i></i>Live</div><h1>Medya yöneticisi</h1><small class="local">Yerel çalışma alanı</small></header>
        <main>
          <aside>
            <h2>Cihaz profilleri</h2>
            <nav>
              {this.profiles.map(item => (
                <button key={item.id} class={this.profileId === item.id && !this.creating ? 'profile active' : 'profile'} click={() => this.choose(item.id)}>
                  <i class={item.target === 'desktop' ? 'monitor' : 'mobile'}></i>
                  <span><b>{item.title}</b><small>{item.detail}</small></span>
                </button>
              ))}
            </nav>
            <button class="add" click={() => this.choose('')}>＋ Yeni profil</button>
          </aside>
          <section class="studio">
            <div class="bar"><h2>{this.title}</h2><small>Önizleme</small></div>
            <div class="canvas">
              {this.file ? (
                <div class={this.desktop ? 'screen wide' : 'screen'} style={{aspectRatio: this.desktop ? 'auto' : this.width + ' / ' + this.height}}>
                  <video src={this.preview} controls loop playsInline preload="auto"></video>
                </div>
              ) : <p>Önizlemek için video seçin.</p>}
            </div>
            <footer>{this.file}<small>{this.desktop ? 'Orijinal video' : this.width + ' × ' + this.height + ' px · ' + this.fps + ' fps'}</small></footer>
          </section>
          <section class="settings">
            <fieldset disabled={this.busy}>
              {this.creating ? <label>Profil adı<input placeholder="sailfish-mini" value={this.profileId} input={e => this.edit('profileId', (e.target as HTMLInputElement).value)} /></label> : null}
              <div class="bar"><h2>Videolar ({this.videos.length})</h2>
                <button class="add" click={() => document.getElementById('upload')?.click()}>＋ Video ekle</button>
                <input hidden id="upload" type="file" accept=".mp4,.mov,.m4v" change={e => {
                  const input = e.target as HTMLInputElement
                  const file = input.files?.[0]
                  if (file) this.send('import', file)
                  input.value = ''
                }}/>
              </div>
              <div class="videos">
                {this.videos.map(v => (
                  <button key={v.name} class={this.file === v.name ? 'clip selected' : 'clip'} click={() => this.pick(v.name)}>
                    <video muted preload="metadata" src={v.url + '#t=0.15'}></video>
                    <span><b>{v.name}</b><small>{v.dimensions}</small><small>{v.detail}</small></span><i></i>
                  </button>
                ))}
              </div>
              <h2>Çıktı ayarları</h2>
              {this.desktop ? <p>Video, ses ve görüntü kalitesi korunarak kopyalanır.</p> : (
                <div>
                  <div class="fields">
                    <label>Genişlik<input type="number" min="64" max="1920" value={this.width} input={e => this.edit('width', (e.target as HTMLInputElement).value)} /></label>
                    <label>Yükseklik<input type="number" min="64" max="1920" value={this.height} input={e => this.edit('height', (e.target as HTMLInputElement).value)} /></label>
                    <label>FPS<input type="number" min="1" max="30" value={this.fps} input={e => this.edit('fps', (e.target as HTMLInputElement).value)} /></label>
                  </div>
                  <p>Sessiz GIF · Merkezden kırpılır</p>
                </div>
              )}
              <button class="save" disabled={!this.file} click={() => this.send('save')}>Profili kaydet</button>
              <button class="primary" disabled={!this.file} click={() => this.send('prepare')}>Çıktı hazırla <span>↓</span></button>
            </fieldset>
            <div role="status">{this.message}</div>
            {this.result ? <a href={this.result} download>Dosyayı indir</a> : null}
          </section>
        </main>
      </div>
    )
  }
}
