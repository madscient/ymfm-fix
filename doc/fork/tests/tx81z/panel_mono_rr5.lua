-- Front panel presses for the mono scene of mkmidi.py: the panel_cfg.lua
-- sequence (Master Volume up, "Init Voice?" and yes twice), then in edit mode
-- Voice Parameter right 7 times to "Edit EG?", yes, 4 times to RR, Data Entry
-- Dec (P5, bit 5) 10 times, taking the RR of operator 1 (the one with OUT 90,
-- at $x18) from 15 to 5; then 5 times to "Function?", yes ("Poly Mode") and
-- Data Entry Inc to "Mono Mode". The last press ends at 26.15 s. run.sh copies
-- this file as panel_cfg.lua when PANEL names it.
PANEL = {
  {5.0, 7.5, ":P2", 0x40},
}
local function press(t, port, mask) table.insert(PANEL, {t, t + 0.15, port, mask}) end
for k = 0, 8 do press(8.0 + 0.4 * k, ":P5", 0x40) end
press(12.0, ":P5", 0x10)
press(12.6, ":P5", 0x10)
for k = 0, 6 do press(13.5 + 0.4 * k, ":P5", 0x40) end
press(16.6, ":P5", 0x10)
for k = 0, 3 do press(17.3 + 0.4 * k, ":P5", 0x40) end
for k = 0, 9 do press(19.0 + 0.4 * k, ":P5", 0x20) end
for k = 0, 4 do press(23.2 + 0.4 * k, ":P5", 0x40) end
press(25.4, ":P5", 0x10)
press(26.0, ":P5", 0x10)
