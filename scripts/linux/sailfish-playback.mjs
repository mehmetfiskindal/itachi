import { copyFileSync, readFileSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'

// Adapt only the isolated GeaStack stage. Fail on incompatible target updates.
const dir = join(process.argv[2], 'platform/main')
const main = join(dir, 'sailfish_main.cpp')
const source = readFileSync(main, 'utf8')
const entry = 'int main(int argc, char **argv)'
const frame = 'gea::framework::app::Application::frame(nowMs);'
for (const anchor of [entry, frame]) {
  if (source.split(anchor).length !== 2) throw new Error('Unexpected GeaStack Sailfish loop: ' + anchor)
}
copyFileSync('linux/sailfish/playback.h', join(dir, 'playback.h'))
writeFileSync(main, source
  // Linux 0.1.13 still lists this no-op event, removed in core 0.1.95.
  .replace("case gea::framework::events::EventType::SettingsToggle:", "")
  .replace(entry, '#include "playback.h"\n\n' + entry)
  .replace(frame, frame + '\n\t\tadvanceLiveBackground(tree, nowMs);'))

// Keep the Gea asset lookup, but let the assembler include the GIF verbatim.
// Millions of C++ initializer tokens exhaust memory on small SDK machines.
const project = process.argv[2]
const assets = join(project, 'generated/gea_embedded_assets_generated.cpp')
const cpp = readFileSync(assets, 'utf8')
const symbol = 'gea_asset_assets_live_gif'
const start = cpp.indexOf('extern "C" __attribute__((weak, aligned(4))) const unsigned char ' + symbol + '[]')
const end = cpp.indexOf('};', start)
if (start < 0 || end < 0) throw new Error('Missing Gea animation asset')
copyFileSync(process.argv[3], join(project, 'live.gif'))
writeFileSync(assets, cpp.slice(0, start) + `
extern "C" const unsigned char ${symbol}[];
asm(R"(
.pushsection .rodata
.balign 4
.global ${symbol}
${symbol}:
.incbin "live.gif"
.popsection
)");` + cpp.slice(end + 2))
const cmake = join(project, 'CMakeLists.txt')
writeFileSync(cmake, readFileSync(cmake, 'utf8') + `
set_source_files_properties(generated/gea_embedded_assets_generated.cpp
  PROPERTIES COMPILE_OPTIONS "-Wa,-I\${CMAKE_CURRENT_SOURCE_DIR}")
`)
