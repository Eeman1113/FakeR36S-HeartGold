#!/bin/sh
# Pokemon HeartGold on DraStic (armv7), for FakeR36S-OS (github.com/Eeman1113/FakeR36S-HeartGold).
# Hands off to appd first so EmulationStation is closed (same as the Celeste port).
PORT=$(cd "$(dirname "$0")" && pwd)
LOG=$PORT/log.txt
if [ "${1:-}" != --stage2 ]; then
    echo "=== HeartGold $(date)" > "$LOG"
    if doas /usr/local/bin/appctl status 2>/dev/null | grep -q "appd: running"; then
        exec doas /usr/local/bin/appctl launch-application "$PORT/run.sh --stage2 >>$PORT/log.txt 2>&1"
    fi
    exec >> "$LOG" 2>&1
fi
echo "-- stage 2, uid=$(id -u)"
doas /usr/local/bin/cpuprofile max 2>/dev/null
doas /usr/local/bin/perfmode on 2>/dev/null       # 1.2 GHz while DraStic runs
export SDL_VIDEODRIVER=kmsdrm SDL_AUDIODRIVER=alsa
# hgshim sits between DraStic and SDL: diagnostics now, the screen layout later
[ -f "$PORT/hgshim.so" ] && export LD_PRELOAD="$PORT/hgshim.so"
export HG_FORCE16=${HG_FORCE16:-0}
export HG_DUMP=${HG_DUMP:-300} HG_DUMP_DIR=$PORT
cd "$PORT/drastic" || exit 1
chmod +x ./drastic 2>/dev/null
free -m
./drastic "$PORT/rom/heartgold.nds"
RC=$?
echo "-- drastic exited rc=$RC"
doas /usr/local/bin/perfmode off 2>/dev/null
doas /usr/local/bin/cpuprofile normal 2>/dev/null
sync
exit $RC
