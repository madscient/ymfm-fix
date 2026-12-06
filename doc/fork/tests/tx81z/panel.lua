-- Loaded by opzlog.lua. Presses the front panel buttons listed in PANEL, each
-- entry {start s, stop s, input port, bit mask}, holding the button from start
-- to stop in emulated time, and logs each change.
local function field_of(tag, mask)
  local port = manager.machine.ioport.ports[tag]
  for _, f in pairs(port.fields) do
    if f.mask == mask then return f end
  end
end
local pressed = {}
panelsub = emu.add_machine_frame_notifier(function()
  local t = manager.machine.time:as_double()
  for i, p in ipairs(PANEL) do
    local f = field_of(p[3], p[4])
    if f then
      local want = (t >= p[1] and t < p[2]) and 1 or 0
      if pressed[i] ~= want then
        f:set_value(want)
        pressed[i] = want
        out:write(string.format("%.6f P %s %02X %d\n", t, p[3], p[4], want))
      end
    end
  end
end)
