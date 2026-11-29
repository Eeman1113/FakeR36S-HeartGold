#!/bin/sh
# Nintendo DS for FakeR36S-OS: launch.sh <rom>, from EmulationStation's nds system.
# Lives in HOME/emus/drastic beside DraStic (armv7, closed source, by Exophase) and hgshim
# (github.com/Eeman1113/FakeR36S-HeartGold), which fixes DraStic's picture on this display,
# auto-saves, and draws the layout (HeartGold gets its own).
# Hands off to appd first, so EmulationStation is closed while a game runs.
EMU=$(cd "$(dirname "$0")" && pwd)
LOG=$EMU/log.txt
if [ "${1:-}" != --stage2 ]; then
    rom=$1
    echo "=== $(date) $rom" > "$LOG"
    fr-playtime begin $$ "$rom" 2>/dev/null   # Screen Time (keeps counting through the handoff)
    q=$(printf '%s' "$rom" | sed "s/'/'\\\\''/g")
    if doas /usr/local/bin/appctl status 2>/dev/null | grep -q "appd: running"; then
        exec doas /usr/local/bin/appctl launch-application "'$EMU/launch.sh' --stage2 '$q' >>'$LOG' 2>&1"
    fi
    exec >> "$LOG" 2>&1
    set -- --stage2 "$rom"
fi
rom=$2
# The game's 4-letter code from the ROM header (offset 12): IPKE is HeartGold (USA).
DS_GAMECODE=$(dd if="$rom" bs=1 skip=12 count=4 2>/dev/null)
# DraStic names saves and states after the ROM file, without its extension.
DS_ROM_NAME=$(basename "$rom"); DS_ROM_NAME=${DS_ROM_NAME%.*}
export DS_GAMECODE DS_ROM_NAME
echo "-- stage 2, game $DS_GAMECODE ($DS_ROM_NAME)"
doas /usr/local/bin/cpuprofile max 2>/dev/null
doas /usr/local/bin/perfmode on 2>/dev/null       # 1.2 GHz while a DS game runs
export SDL_VIDEODRIVER=kmsdrm SDL_AUDIODRIVER=alsa
[ -f "$EMU/hgshim.so" ] && export LD_PRELOAD="$EMU/hgshim.so"
cd "$EMU" || exit 1
chmod +x ./drastic 2>/dev/null
./drastic "$rom"
RC=$?
echo "-- drastic exited rc=$RC"
doas /usr/local/bin/perfmode off 2>/dev/null
doas /usr/local/bin/cpuprofile normal 2>/dev/null
sync
exit $RC
