import { test } from 'node:test'
import assert from 'node:assert/strict'
import { mkdtempSync, readdirSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { execFileSync } from 'node:child_process'
import { prepare, selectAsset as resolveAsset } from './assets.mjs'

// Asset Manager lets users edit sources and dimensions independently of the tests.
const portrait = { target: 'sailfish', width: 360, height: 840, fps: 12 }
const profiles = {
  desktop: { target: 'desktop', sources: ['video.mp4'] },
  sailfish: { ...portrait, sources: ['sailfish_21_9.mp4', 'sailfish_fit.mp4', 'video.mp4'] },
  'sailfish-fit': { ...portrait, sources: ['sailfish_fit.mp4'] },
  'sailfish-16-9': { ...portrait, height: 640, sources: ['video.mp4'] }
}
const selectAsset = (name, target, override, dir) => resolveAsset(name, target, override, dir, profiles)

function fixture(t, files) {
  const dir = mkdtempSync(join(tmpdir(), 'live assets '))
  t.after(() => rmSync(dir, { recursive: true, force: true }))
  for (const file of files) writeFileSync(join(dir, file), 'fixture')
  return dir
}

test('desktop and Sailfish choose different sources and keep fallback order', t => {
  const dir = fixture(t, ['video.mp4'])
  const mobile = () => selectAsset('sailfish', 'sailfish', '', dir).source
  assert.equal(mobile(), join(dir, 'video.mp4'))
  for (const name of ['sailfish_fit.mp4', 'sailfish_21_9.mp4']) {
    writeFileSync(join(dir, name), 'fixture')
    assert.equal(mobile(), join(dir, name))
  }
  assert.equal(selectAsset('desktop', 'desktop', '', dir).source, join(dir, 'video.mp4'))
  assert.equal(selectAsset('sailfish-fit', 'sailfish', '', dir).source, join(dir, 'sailfish_fit.mp4'))
})

test('explicit overrides win and invalid overrides never fall back', t => {
  const dir = fixture(t, ['video.mp4', 'my clip.MOV', 'other.txt'])
  const pick = file => selectAsset('desktop', 'desktop', join(dir, file), dir)
  assert.equal(pick('my clip.MOV').source, join(dir, 'my clip.MOV'))
  assert.throws(() => pick('missing.mp4'), /No video/)
  assert.throws(() => pick('other.txt'), /Expected MP4/)
  assert.throws(() => selectAsset('sailfish-fit', 'sailfish', '', dir), /No video/)
  assert.throws(() => selectAsset('desktop', 'sailfish', '', dir), /not a sailfish/)
  assert.throws(() => selectAsset('unknown'), /Unknown asset/)
})

test('desktop bundle contains only the current video after a format change', t => {
  const dir = fixture(t, ['video.mp4', 'other.m4v'])
  const out = join(dir, 'output')
  for (const file of ['video.mp4', 'other.m4v']) {
    prepare(selectAsset('desktop', 'desktop', join(dir, file), dir), out)
  }
  assert.deepEqual(readdirSync(out), ['video.m4v'])
})

test('Sailfish conversion produces the selected portrait size with multiple frames', t => {
  const dir = fixture(t, [])
  const video = join(dir, 'test.mp4')
  execFileSync('ffmpeg', ['-loglevel', 'error', '-f', 'lavfi', '-i', 'testsrc2=size=96x64:duration=0.5', '-c:v', 'mpeg4', video])
  for (const [name, height] of [['sailfish', 840], ['sailfish-fit', 840], ['sailfish-16-9', 640]]) {
    const gif = prepare(selectAsset(name, 'sailfish', video), dir)
    const data = execFileSync('ffprobe', ['-v', 'error', '-count_frames', '-show_entries', 'stream=width,height,nb_read_frames', '-of', 'json', gif])
    const [stream] = JSON.parse(data).streams
    assert.equal(stream.width, 360)
    assert.equal(stream.height, height)
    assert.ok(Number(stream.nb_read_frames) > 1)
  }
})

test('repo Linux launchers pass the selected video to mpv, including spaces', t => {
  const dir = fixture(t, ['example clip.mov'])
  const video = join(dir, 'example clip.mov')
  writeFileSync(join(dir, 'mpv'), '#!/usr/bin/env bash\necho "${!#}"\n', { mode: 0o755 })
  const env = { ...process.env, PATH: dir + ':' + process.env.PATH, LIVE_DATA_DIR: '', LIVE_PROFILE: 'desktop', LIVE_VIDEO: video }
  for (const script of ['live-app.sh', 'live-saver.sh']) {
    const out = execFileSync('bash', ['linux/' + script], { env, encoding: 'utf8' })
    assert.equal(out.trim(), video)
  }
})
