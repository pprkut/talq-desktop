#!/bin/bash
# sound-session.sh <command...>: runs the command in a sound system of its own (D-Bus, PipeWire with
# its PulseAudio server) and an empty home, so a test neither hears nor touches the real ones.
#
# Two outputs, "out1" and "out2", and two microphones, "mic1" and "mic2". Whatever is played into
# "voice1" or "voice2" is what the microphone of that number hears.
set -euo pipefail

if [ -z "${TALQ_SOUND_SESSION:-}" ]; then
    dir=$(mktemp -d)
    status=0
    TALQ_SOUND_SESSION=$dir HOME=$dir XDG_CONFIG_HOME=$dir/config XDG_CACHE_HOME=$dir/cache \
    XDG_DATA_HOME=$dir/data XDG_STATE_HOME=$dir/state XDG_RUNTIME_DIR=$dir/run \
    PULSE_SERVER=unix:$dir/run/pulse/native PIPEWIRE_REMOTE=pipewire-0 \
        dbus-run-session -- "$0" "$@" || status=$?
    rm -rf "$dir"
    exit $status
fi

mkdir -p -m 700 "$XDG_RUNTIME_DIR"
log=$TALQ_SOUND_SESSION/sound.log
servers=()
trap 'kill "${servers[@]}" 2>/dev/null || true' EXIT
pipewire >>"$log" 2>&1 & servers+=($!)
sleep 0.3
wireplumber >>"$log" 2>&1 & servers+=($!)
pipewire-pulse >>"$log" 2>&1 & servers+=($!)
for _ in $(seq 50); do pactl info >/dev/null 2>&1 && break; sleep 0.1; done
pactl info >/dev/null || { cat "$log"; exit 1; }

for n in 1 2; do
    pactl load-module module-null-sink sink_name=out$n sink_properties=device.description=Speakers$n
    pactl load-module module-null-sink sink_name=voice$n sink_properties=device.description=Voice$n
    pactl load-module module-remap-source source_name=mic$n master=voice$n.monitor \
          source_properties=device.description=Microphone$n
done >/dev/null
pactl set-default-sink out1
pactl set-default-source mic1
sleep 0.5

status=0
"$@" || status=$?
exit $status
