-- MAME autoboot script for the tx81z driver. Writes opzlog.txt in the current
-- directory, one line per event, with the emulated time in seconds:
--   <t> W <reg> <value>   a write to a YM2414 register ($2000 address, $2001 data)
--   <t> S <value>         a read of the YM2414 status whose value changed
--   <t> M <value>         a read of the CPU's serial receive register (MIDI in)
--   <t> L <0|1> <value>   a write to the HD44780 (0 command, 1 data; see lcd.py)
--   <t> P <port> <mask> <0|1>   a front panel press or release (panel.lua)
-- If panel_cfg.lua is in the current directory, panel.lua presses the buttons
-- it lists.
out = io.open("opzlog.txt", "w")
local space = manager.machine.devices[":maincpu"].spaces["program"]
local addr = 0
local last_status = -1
local function now() return manager.machine.time:as_double() end
wtap = space:install_write_tap(0x2000, 0x2001, "opzw", function(offset, data, mask)
  if offset == 0x2000 then
    addr = data
  else
    out:write(string.format("%.6f W %02X %02X\n", now(), addr, data))
  end
end)
rtap = space:install_read_tap(0x2000, 0x2001, "opzr", function(offset, data, mask)
  if offset == 0x2001 and data ~= last_status then
    out:write(string.format("%.6f S %02X\n", now(), data))
    last_status = data
  end
end)
mtap = space:install_read_tap(0x0012, 0x0012, "sci", function(offset, data, mask)
  out:write(string.format("%.6f M %02X\n", now(), data))
end)
lcdtap = space:install_write_tap(0x4000, 0x4001, "lcd", function(offset, data, mask)
  out:write(string.format("%.6f L %d %02X\n", now(), offset & 1, data))
end)
stopsub = emu.add_machine_stop_notifier(function() out:close() end)
-- MAME runs this script in its own environment; the other files are loaded
-- into it so that they see out and PANEL
local cfg = loadfile("panel_cfg.lua", "t", _ENV)
if cfg then
  cfg()
  if PANEL then loadfile("panel.lua", "t", _ENV)() end
end
