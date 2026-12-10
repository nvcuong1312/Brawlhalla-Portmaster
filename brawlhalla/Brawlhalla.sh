#!/bin/bash
XDG_DATA_HOME=${XDG_DATA_HOME:-$HOME/.local/share}
if [ -d /opt/system/Tools/PortMaster ]; then
    controlfolder=/opt/system/Tools/PortMaster
elif [ -d /opt/tools/PortMaster ]; then
    controlfolder=/opt/tools/PortMaster
elif [ -d "$XDG_DATA_HOME/PortMaster" ]; then
    controlfolder="$XDG_DATA_HOME/PortMaster"
else
    controlfolder=/roms/ports/PortMaster
fi
source "$controlfolder/control.txt" || exit 1
[ -f "$controlfolder/mod_${CFW_NAME}.txt" ] && source "$controlfolder/mod_${CFW_NAME}.txt"
get_controls
GAMEDIR=/${directory#/}/ports/brawlhalla
CONFDIR="$GAMEDIR/conf"
mkdir -p "$CONFDIR" || exit 1
cd "$GAMEDIR" || exit 1
exec > "$GAMEDIR/log.txt" 2>&1
export XDG_DATA_HOME="$CONFDIR"
export LD_LIBRARY_PATH="$GAMEDIR/libs.${DEVICE_ARCH}:${LD_LIBRARY_PATH:-}"
export SDL_GAMECONTROLLERCONFIG="$sdl_controllerconfig"
if [ "$DEVICE_ARCH" != aarch64 ]; then
    pm_message 'Brawlhalla development runtime requires ARM64.'
    pm_finish
    exit 1
fi
if ! python3 -u setup/setup-apk.py "$GAMEDIR" > setup-log.txt 2>&1; then
    pm_message "Brawlhalla APK setup failed. See $GAMEDIR/setup-log.txt"
    pm_finish
    exit 1
fi
chmod +x ./brawlhalla_host64
pm_platform_helper "$GAMEDIR/brawlhalla_host64"
bash setup/run-client.sh "$GAMEDIR"
status=$?
printf 'Brawlhalla development run exit code: %s\n' "$status"
pm_finish
exit "$status"
