import { copyFileSync, mkdirSync, readFileSync, renameSync, rmSync, statSync } from 'node:fs'
import { spawnSync } from 'node:child_process'
import { basename, extname, join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'

const root = fileURLToPath(new URL('../', import.meta.url))
const profiles = JSON.parse(readFileSync(join(root, 'assets/profiles.json'), 'utf8'))

export function selectAsset(name, target, override = process.env.LIVE_VIDEO, dir = join(root, 'assets'), catalog = profiles) {
  if (!Object.hasOwn(catalog, name)) throw new Error('Unknown asset profile: ' + name)
  const profile = catalog[name]
  if (target && profile.target !== target) throw new Error(`${name} is not a ${target} profile`)
  const candidates = override ? [resolve(override)] : profile.sources.map(file => join(dir, file))
  const source = candidates.find(file => statSync(file, { throwIfNoEntry: false })?.isFile())
  if (!source) throw new Error(`No video for ${name}: ${candidates.join(', ')}`)
  if (!/\.(mp4|mov|m4v)$/i.test(source)) throw new Error('Expected MP4, MOV or M4V')
  return { ...profile, name, source }
}

export function prepare(asset, dir) {
  const { target, source, width, height, fps } = asset
  mkdirSync(dir, { recursive: true })
  if (target === 'desktop') {
    const output = join(dir, 'video' + extname(source).toLowerCase())
    copyFileSync(source, output)
    for (const ext of ['mp4', 'mov', 'm4v']) {
      const old = join(dir, 'video.' + ext)
      if (old !== output) rmSync(old, { force: true })
    }
    return output
  }
  if (![width, height, fps].every(n => Number.isInteger(n) && n > 0)) throw new Error('Invalid animation dimensions or fps')
  const output = join(dir, 'live.gif')
  const temp = join(dir, 'live-' + process.pid + '.gif')
  const size = width + ':' + height
  const filter = `fps=${fps},scale=${size}:force_original_aspect_ratio=increase,crop=${size},setsar=1,split[a][b];[a]palettegen[p];[b][p]paletteuse=dither=bayer`
  try {
    const result = spawnSync('ffmpeg', ['-nostdin', '-loglevel', 'error', '-y', '-i', source, '-an', '-vf', filter, '-loop', '0', temp], { stdio: 'inherit' })
    if (result.error) throw result.error
    if (result.status !== 0 || !statSync(temp).size) throw new Error('Animation conversion failed')
    renameSync(temp, output)
    return output
  } finally {
    rmSync(temp, { force: true })
  }
}

function main([action = 'list', name, target]) {
  if (action === 'list') {
    for (const [id, profile] of Object.entries(profiles)) {
      const size = profile.width ? `${profile.width}×${profile.height} @ ${profile.fps} fps` : 'original'
      let source
      try { source = basename(selectAsset(id).source) } catch (error) { source = error.message }
      console.log([id, size, source].join('\t'))
    }
    return
  }
  const profile = name === '--target' ? process.env.LIVE_PROFILE || target : name || process.env.LIVE_PROFILE || 'desktop'
  const asset = selectAsset(profile, target)
  if (action === 'resolve') return console.log(asset.source)
  if (action !== 'prepare') throw new Error('Usage: npm run assets -- [list|resolve|prepare] [profile]')
  const dest = join(root, 'dist/managed', target === 'desktop' ? 'desktop' : asset.name)
  console.error(`[assets] ${asset.name} ← ${basename(asset.source)}`)
  console.log(prepare(asset, dest))
}

const isDirectRun = process.argv[1] && (
  process.platform === 'win32'
    ? resolve(process.argv[1]).toLowerCase() === fileURLToPath(import.meta.url).toLowerCase()
    : resolve(process.argv[1]) === fileURLToPath(import.meta.url)
)

if (isDirectRun) {
  try { main(process.argv.slice(2)) } catch (error) {
    console.error(error.message)
    process.exitCode = 1
  }
}
