#!/bin/sh
# Run the TX81Z (firmware 1.6, MAME's default) with the test MIDI file and the
# panel presses, logging the YM2414 accesses and recording the sound.
# usage: sh run.sh <tx81z binary> <rompath> <run dir> [emulated seconds]
# The run dir gets opzlog.txt, out.wav, run.txt (MAME's output) and what MAME
# keeps (cfg/, nvram/). The NVRAM left by an earlier run is removed, so that
# each run starts from an empty one, as panel_cfg.lua expects. notes.mid comes
# from mkmidi.py; it is made in the run dir if absent there.
# No window and no sound output: -video none, and SDL's dummy drivers. The
# sound goes through -sound sdl, as -sound none leaves the recorded mix silent.
BIN="$1"
ROMS="$2"
R="$3"
SECS="${4:-36}"
T=$(cd "$(dirname "$0")" && pwd)
[ -x "$BIN" ] && [ -d "$ROMS" ] && [ -n "$R" ] || {
  echo "usage: sh run.sh <tx81z binary> <rompath> <run dir> [emulated seconds]"; exit 2; }
mkdir -p "$R" || exit 1
rm -f "$R/nvram/tx81z/nvram" "$R/opzlog.txt" "$R/out.wav" "$R/run.txt"
[ -f "$R/notes.mid" ] || python3 "$T/mkmidi.py" "$R/notes.mid" || exit 1
cp "$T/opzlog.lua" "$T/panel.lua" "$T/panel_cfg.lua" "$R/"
ROMS=$(cd "$ROMS" && pwd)
cd "$R" || exit 1
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy "$BIN" tx81z -rompath "$ROMS" -midiin notes.mid \
  -video none -sound sdl -nothrottle -seconds_to_run "$SECS" -skip_gameinfo \
  -autoboot_script opzlog.lua -wavwrite out.wav > run.txt 2>&1
echo "rc=$? $(wc -l < opzlog.txt) log lines, $(stat -c %s out.wav 2>/dev/null) bytes of sound"
