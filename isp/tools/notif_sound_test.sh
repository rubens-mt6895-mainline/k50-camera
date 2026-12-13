#!/bin/bash
# notif_sound_test.sh -- does a synthetic KNotification with the powerdevil event
# hints make plasmashell play a sound?  Detects it by watching PulseAudio/PipeWire
# playback streams (sink-inputs) while the notification is delivered.
#   usage: notif_sound_test.sh [eventId] [appName]
EV=${1:-pluggedin}
APP=${2:-powerdevil}
X=$(ls /run/user/1000/xauth_* 2>/dev/null | head -1)
RUN() {
	runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 WAYLAND_DISPLAY=wayland-0 \
		DISPLAY=:1 XAUTHORITY="$X" DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus "$@"
}

before=$(RUN pactl list short sink-inputs 2>/dev/null | wc -l)
RUN gdbus call --session --dest org.freedesktop.Notifications \
	--object-path /org/freedesktop/Notifications \
	--method org.freedesktop.Notifications.Notify \
	"$APP" 0 "" "Power source connected (test)" "synthetic test notification" "[]" \
	"{'x-kde-eventId': <'$EV'>, 'x-kde-appname': <'$APP'>}" 4000 >/dev/null 2>&1

hits=0
max=0
for _ in $(seq 1 40); do
	n=$(RUN pactl list short sink-inputs 2>/dev/null | wc -l)
	[ "$n" -gt "$before" ] && hits=$((hits + 1))
	[ "$n" -gt "$max" ] && max=$n
	sleep 0.1
done
echo "event=$EV app=$APP baseline=$before peak=$max sound_samples=$hits"
