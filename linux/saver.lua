-- Itachi Screen Saver — exit on any key press or mouse activity after startup grace period
local mp = require("mp")

local start_time = mp.get_time()
local grace_seconds = 0.6
local move_threshold = 8
local initial_x = nil
local initial_y = nil

local function should_exit()
  return (mp.get_time() - start_time) >= grace_seconds
end

local function quit_saver()
  if should_exit() then
    mp.command("quit")
  end
end

mp.observe_property("mouse-pos", "native", function(_, pos)
  if not pos then
    return
  end
  if not should_exit() then
    initial_x = pos.x
    initial_y = pos.y
    return
  end
  if initial_x == nil or initial_y == nil then
    initial_x = pos.x
    initial_y = pos.y
    return
  end
  local dx = math.abs((pos.x or 0) - initial_x)
  local dy = math.abs((pos.y or 0) - initial_y)
  if dx >= move_threshold or dy >= move_threshold then
    mp.command("quit")
  end
end)

local exit_keys = {
  "ESC", "ENTER", "SPACE", "BS", "TAB",
  "UP", "DOWN", "LEFT", "RIGHT",
  "MBTN_LEFT", "MBTN_RIGHT", "MBTN_MID",
  "ANY_UNICODE"
}

for _, key in ipairs(exit_keys) do
  mp.add_forced_key_binding(key, "itachi-saver-exit-" .. key, quit_saver)
end
