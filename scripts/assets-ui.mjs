import { execFile } from 'node:child_process'
import { promisify } from 'node:util'
import { createServer } from 'node:http'
import { createReadStream, createWriteStream, readFileSync, readdirSync, statSync, renameSync, writeFileSync, rmSync, linkSync } from 'node:fs'
import { pipeline } from 'node:stream/promises'
import { extname, join } from 'node:path'
import { fileURLToPath } from 'node:url'
import { randomUUID, createHash } from 'node:crypto'
import { build } from 'vite'
import { geaPlugin } from '@geajs/vite-plugin'
import { prepare } from './assets.mjs'

const root = fileURLToPath(new URL('../', import.meta.url))
const assets = join(root, 'assets')
const manifest = join(assets, 'profiles.json')
const port = Number(process.env.LIVE_UI_PORT || 4178)
if (!Number.isInteger(port) || port < 1 || port > 65535) {
  console.error('LIVE_UI_PORT için 1 ile 65535 arasında bir port seçin.')
  process.exit(1)
}
const host = '127.0.0.1:' + port
const origin = 'http://' + host
const instance = createHash('sha256').update(root).digest('hex')
const files = new Map()
const types = { '.js':'text/javascript', '.css':'text/css', '.html':'text/html', '.mov':'video/quicktime', '.mp4':'video/mp4', '.m4v':'video/mp4', '.gif':'image/gif' }
const media = /\.(mp4|m4v|mov)$/i
const outputs = new Map()

const probe = promisify(execFile)
const metadata = new Map()

async function describe(file) {
  try {
    const { stdout } = await probe('ffprobe', [
      '-v', 'error', '-select_streams', 'v:0', '-show_entries',
      'stream=width,height:stream_side_data=rotation:format=duration', '-of', 'json', file
    ], { timeout: 5000 })
    const { streams, format } = JSON.parse(stdout)
    let { width, height, side_data_list } = streams[0]
    if (side_data_list?.some(item => Math.abs(item.rotation) % 180 === 90)) {
      [width, height] = [height, width]
    }
    return { width, height, duration: Number(format.duration) || 0 }
  } catch {
    // Still allow the browser to preview local files without ffprobe.
    return {}
  }
}

function videoFiles() {
  return readdirSync(assets, { withFileTypes: true })
    .filter(file => file.isFile() && media.test(file.name))
    .map(file => file.name)
    .sort()
}

async function catalog() {
  const names = videoFiles()
  for (const name of metadata.keys()) if (!names.includes(name)) metadata.delete(name)
  const videos = []
  for (const name of names) {
    const file = join(assets, name)
    const stat = statSync(file, { throwIfNoEntry: false })
    if (!stat?.isFile()) continue
    const version = stat.size + '-' + stat.mtimeMs
    if (metadata.get(name)?.version !== version) {
      metadata.set(name, { version, info: describe(file) })
    }
    videos.push({ name, version, bytes: stat.size, ...await metadata.get(name).info })
  }
  const raw = readFileSync(manifest)
  return { profiles: JSON.parse(raw), videos, revision: createHash('sha256').update(raw).digest('hex') }
}

function check(value, message = 'Geçersiz istek') {
  if (!value) throw new Error(message)
}

function stream(req, res, path) {
  const size = statSync(path).size
  const range = /^bytes=(\d+)-(\d*)$/.exec(req.headers.range || '')
  const start = range ? Number(range[1]) : 0
  const end = range?.[2] ? Math.min(size - 1, Number(range[2])) : size - 1
  if (start > end) return res.writeHead(416).end()
  if (range) res.setHeader('Content-Range', `bytes ${start}-${end}/${size}`)
  res.writeHead(range ? 206 : 200, {
    'Content-Type': types[extname(path).toLowerCase()],
    'Accept-Ranges': 'bytes', 'Content-Length': end - start + 1
  })
  const source = createReadStream(path, { start, end })
  res.on('close', () => source.destroy())
  source.on('error', () => res.destroy()).pipe(res)
}

const server = createServer(async (req, res) => {
  res.setHeader('Cache-Control', 'no-store')
  res.setHeader('Cross-Origin-Resource-Policy', 'same-origin')
  res.setHeader('Content-Security-Policy', "default-src 'self'; style-src 'self' 'unsafe-inline'; frame-ancestors 'none'; base-uri 'none'")
  const json = data => res.writeHead(200, { 'Content-Type': 'application/json' }).end(JSON.stringify(data))
  try {
    check(req.headers.host === host)
    const url = new URL(req.url, origin)
    if (req.method === 'GET' && url.pathname === '/api/instance') {
      return json({ instance, ready: files.size > 0 })
    }
    if (!files.size) return res.writeHead(503, { 'Retry-After': '1' }).end('Live hazırlanıyor…')
    const route = url.pathname
    const name = url.searchParams.get('name')
    if (req.method === 'GET') {
      if (files.has(route)) return stream(req, res, files.get(route))
      if (route === '/api/catalog') return json(await catalog())
      if (route === '/video' && videoFiles().includes(name)) return stream(req, res, join(assets, name))
      if (route === '/output' && outputs.has(name)) return stream(req, res, outputs.get(name))
      return res.writeHead(404).end()
    }
    check(req.method === 'POST' && req.headers.origin === origin && req.headers['x-live-ui'] === '1')
    if (route === '/api/import') {
      check(media.test(name) && !/[\\/\x00-\x1f]/.test(name) && !name.startsWith('.'), 'MP4, MOV veya M4V seçin.')
      check(Number(req.headers['content-length']) > 0, 'Dosya boş.')
      const temp = join(assets, '.' + randomUUID())
      try {
        await pipeline(req, createWriteStream(temp, { flags: 'wx' }))
        linkSync(temp, join(assets, name))
      } finally { rmSync(temp, { force: true }) }
      return json(await catalog())
    }
    check(['/api/save', '/api/prepare'].includes(route))
    let body = ''
    for await (const chunk of req.setEncoding('utf8')) {
      body += chunk
      check(body.length < 8192)
    }
    const { id, source, width, height, fps, revision, create } = JSON.parse(body)
    const state = await catalog()
    check(revision === state.revision, 'Profiller değişti. Sayfayı yenileyin.')
    check(typeof id === 'string' && /^[a-z0-9][a-z0-9-]{0,48}$/.test(id), 'Profil adı küçük harf, rakam ve tire içerebilir.')
    const prev = Object.hasOwn(state.profiles, id) ? state.profiles[id] : null
    check(create ? !prev : prev, 'Bu profil adı kullanılıyor veya profil bulunamadı.')
    check(state.videos.some(v => v.name === source), 'Bir video seçin.')
    const profile = { target: prev?.target || 'sailfish', sources: [source, ...(prev?.sources || []).filter(v => v !== source)] }
    if (profile.target === 'sailfish') {
      check([width, height].every(n => Number.isInteger(n) && n >= 64 && n <= 1920) &&
        Number.isInteger(fps) && fps >= 1 && fps <= 30, 'Boyut 64–1920 piksel, kare hızı 1–30 olmalı.')
      Object.assign(profile, { width, height, fps })
    }
    if (route === '/api/save') {
      state.profiles[id] = profile
      const temp = manifest + '.' + randomUUID()
      writeFileSync(temp, JSON.stringify(state.profiles, null, 2) + '\n')
      renameSync(temp, manifest)
      return json(await catalog())
    }
    const output = prepare({ ...profile, source: join(assets, source) }, join(root, 'dist/managed', id))
    outputs.set(id, output)
    return json({ path: output.slice(root.length).replace(/\\/g, '/'), bytes: statSync(output).size })
  } catch (e) {
    res.writeHead(400, { 'Content-Type': 'application/json' }).end(JSON.stringify({
      error: e.code === 'EEXIST' ? 'Bu adla bir video zaten var.' : e.code ? 'Dosya işlenemedi. Terminali kontrol edin.' : e.message
    }))
  }
})

server.on('error', async error => {
  if (error.code === 'EADDRINUSE') {
    const existing = await fetch(origin + '/api/instance', {
      redirect: 'error', signal: AbortSignal.timeout(1500)
    }).then(response => response.json()).catch(() => null)
    if (existing?.instance === instance) {
      console.log(existing.ready ? 'Live zaten çalışıyor' : 'Live başlatılıyor', origin)
      return
    }
    const other = port === 65535 ? 4178 : port + 1
    console.error(`Port ${port} kullanımda. Başka bir port için LIVE_UI_PORT=${other} npm run assets:ui`)
  } else {
    console.error('Live başlatılamadı', error.message)
  }
  process.exitCode = 1
})

// Reserve the port before Vite empties the directory served by the active UI.
server.listen(port, '127.0.0.1', async () => {
  try {
    const outDir = join(root, port === 4178 ? 'dist/manager' : 'dist/manager-' + port)
    await build({ root: join(root, 'manager'), configFile: false, plugins: [geaPlugin()], build: { outDir, emptyOutDir: true } })
    for (const name of readdirSync(join(outDir, 'assets'))) files.set('/assets/' + name, join(outDir, 'assets', name))
    files.set('/', join(outDir, 'index.html'))
    console.log('Live · ' + origin)
  } catch (error) {
    server.close()
    console.error('Arayüz derlenemedi', error.message)
    process.exitCode = 1
  }
})
