-- Itachi HUD overlay for mpv (matches src/index.tsx & src/styles.css)
local mp = require("mp")

local overlay = mp.create_osd_overlay("ass-events")
local hud_visible = true

local function render()
  if not hud_visible then
    overlay.data = ""
    overlay:update()
    return
  end

  local clock = os.date("%H:%M")

  -- ASS uses BGR hex colors:
  -- #ef4444 -> 4444EF, #f8fafc -> FCFAF8, #080608 -> 080608, #dc2626 -> 2626DC
  local eyebrow = "{\\an1\\pos(48,608)\\fnInter\\fs14\\fsp2\\b1\\1c&H4444EF&\\bord0\\shad0}UCHIHA ITACHI · MANGEKYOU SHARINGAN"
  local time_line = "{\\an1\\pos(48,668)\\fnInter\\fs56\\fsp2\\b0\\1c&HFCFAF8&\\bord0\\shad0}" .. clock
  local hint = "{\\an1\\pos(48,690)\\fnInter\\fs14\\fsp0\\b0\\1c&HFCFAF8&\\1a&H59&\\bord0\\shad0}ESC çıkış · M ses · SPACE duraklat · F tam ekran · tıkla HUD gizle"

  -- Subtle translucent dark card behind HUD using ASS vector drawing
  local card = "{\\an7\\pos(28,576)\\p1\\1c&H080608&\\1a&H8C&\\3c&H2626DC&\\3a&HA6&\\bord1\\shad0}" ..
    "m 12 0 l 478 0 b 485 0 490 5 490 12 l 490 116 b 490 123 485 128 478 128 " ..
    "l 12 128 b 5 128 0 123 0 116 l 0 12 b 0 5 5 0 12 0{\\p0}"

  overlay.res_x = 1280
  overlay.res_y = 720
  overlay.data = card .. "\n" .. eyebrow .. "\n" .. time_line .. "\n" .. hint
  overlay:update()
end

mp.register_script_message("toggle-hud", function()
  hud_visible = not hud_visible
  render()
end)

mp.add_periodic_timer(1, render)
render()
