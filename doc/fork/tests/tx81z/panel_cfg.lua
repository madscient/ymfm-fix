-- Front panel presses for a TX81Z that starts from an empty NVRAM: it boots in
-- utility mode with the master volume at 0 and empty voices (every TL written
-- as FFh). Hold Master Volume up (port P2, bit 6) from 5 to 7.5 s, step the
-- utility items to "Init Voice?" with Voice Parameter right (P5, bit 6) nine
-- times, and answer yes twice with Data Entry Inc (P5, bit 4). The firmware
-- then stays in edit mode with the initialized voice; Edit/Compare would switch
-- back to the empty stored voice. The port tags and masks are those of MAME's
-- tx81z driver.
PANEL = {
  {5.0, 7.5, ":P2", 0x40},
}
for k = 0, 8 do
  local t = 8.0 + 0.4 * k
  table.insert(PANEL, {t, t + 0.15, ":P5", 0x40})
end
table.insert(PANEL, {12.0, 12.15, ":P5", 0x10})
table.insert(PANEL, {12.6, 12.75, ":P5", 0x10})
