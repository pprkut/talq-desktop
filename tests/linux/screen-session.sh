#!/bin/bash
# screen-session.sh wayland|x11 <command...>: runs the command on a screen of its own, 1280x720.
# Within sound-session.sh, whose D-Bus and PipeWire it needs.
#
#   wayland   sway, with xdg-desktop-portal and its helper for sway, which here shares the screen
#             without asking
#   x11       Xvfb, without a portal
#
# TALQ_SCREEN_COLOUR is a command that makes the whole screen one colour: rrggbb, in place of its %.
set -euo pipefail
kind=$1; shift
servers=()
trap 'kill "${servers[@]}" 2>/dev/null || true' EXIT
log=$TALQ_SOUND_SESSION/screen.log
wait_for() { for _ in $(seq 100); do "$@" >/dev/null 2>&1 && return; sleep 0.1; done; cat "$log"; return 1; }

if [ "$kind" = x11 ]; then
    export DISPLAY=:47
    Xvfb $DISPLAY -screen 0 1280x720x24 -noreset >>"$log" 2>&1 & servers+=($!)
    wait_for xsetroot -solid '#d02020'
    export QT_QPA_PLATFORM=xcb TALQ_SCREEN_COLOUR='xsetroot -solid #%'
else
    unset DISPLAY
    export WLR_BACKENDS=headless WLR_LIBINPUT_NO_DEVICES=1 WLR_RENDERER=pixman
    export XDG_CURRENT_DESKTOP=sway XDG_SESSION_TYPE=wayland SWAYSOCK=$XDG_RUNTIME_DIR/sway.sock
    mkdir -p "$XDG_CONFIG_HOME/xdg-desktop-portal-wlr"
    printf 'output HEADLESS-1 resolution 1280x720\noutput * bg #d02020 solid_color\nxwayland disable\n' >"$XDG_CONFIG_HOME/sway"
    printf '[screencast]\nchooser_type=none\noutput_name=HEADLESS-1\n' >"$XDG_CONFIG_HOME/xdg-desktop-portal-wlr/config"
    sway -c "$XDG_CONFIG_HOME/sway" >>"$log" 2>&1 & servers+=($!)
    wait_for swaymsg -t get_outputs
    WAYLAND_DISPLAY=$(basename "$(find "$XDG_RUNTIME_DIR" -name 'wayland-?' | head -1)")
    export WAYLAND_DISPLAY QT_QPA_PLATFORM=wayland TALQ_SCREEN_COLOUR='swaymsg output * bg #% solid_color'
    dbus-update-activation-environment WAYLAND_DISPLAY XDG_CURRENT_DESKTOP XDG_SESSION_TYPE
    sleep 0.5
fi
status=0
"$@" || status=$?
[ $status = 0 ] || cat "$log"
exit $status
