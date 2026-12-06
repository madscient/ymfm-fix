#!/bin/sh
# Run the TX81Z (firmware 1.6, MAME's default) with a test MIDI file and the
# panel presses, logging the YM2414 accesses and recording the sound.
# usage: [SCENE=notes|steal|mono] [PANEL=<file in this folder>] \
#        sh run.sh <tx81z binary> <rompath> <run dir> [emulated seconds]
# SCENE picks the mkmidi.py scene (default notes), written to notes.mid in the
# run dir each time. PANEL picks the panel presses (default panel_cfg.lua;
# panel_mono_rr5.lua for the mono scene), copied as panel_cfg.lua.
# The run dir gets opzlog.txt, out.wav, run.txt (MAME's output) and what MAME
# keeps (cfg/, nvram/). The NVRAM left by an earlier run is removed, so that
# each run starts from an empty one, as the panel presses expect.
# No window and no sound output: -video none, and SDL's dummy drivers. The
# sound goes through -sound sdl, as -sound none leaves the recorded mix silent.
BIN="$1"
ROMS="$2"
R="$3"
SECS="${4:-36}"
T=$(cd "$(dirname "$0")" && pwd)
[ -x "$BIN" ] && [ -d "$ROMS" ] && [ -n "$R" ] && [ -f "$T/${PANEL:-panel_cfg.lua}" ] || {
  echo "usage: [SCENE=...] [PANEL=...] sh run.sh <tx81z binary> <rompath> <run dir> [emulated seconds]"; exit 2; }
mkdir -p "$R" || exit 1
rm -f "$R/nvram/tx81z/nvram" "$R/opzlog.txt" "$R/out.wav" "$R/run.txt"
python3 "$T/mkmidi.py" "$R/notes.mid" --scene "${SCENE:-notes}" || exit 1
cp "$T/opzlog.lua" "$T/panel.lua" "$R/"
cp "$T/${PANEL:-panel_cfg.lua}" "$R/panel_cfg.lua"
ROMS=$(cd "$ROMS" && pwd)
cd "$R" || exit 1
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy "$BIN" tx81z -rompath "$ROMS" -midiin notes.mid \
  -video none -sound sdl -nothrottle -seconds_to_run "$SECS" -skip_gameinfo \
  -autoboot_script opzlog.lua -wavwrite out.wav > run.txt 2>&1
echo "rc=$? $(wc -l < opzlog.txt) log lines, $(stat -c %s out.wav 2>/dev/null) bytes of sound"
