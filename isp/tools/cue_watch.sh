#!/bin/bash
# Cue watcher: beep on the TA's press/lift prompts so the user knows the rhythm.
LOG=/var/log/goodix-fprintd-enroll.log
play() {
	su k50 -c "XDG_RUNTIME_DIR=/run/user/1000 pw-play /opt/goodixta/cues/$1.wav" >/dev/null 2>&1 &
}
tail -n0 -F "$LOG" 2>/dev/null | while IFS= read -r line; do
	case "$line" in
	*"put finger on sensor"*) play press ;;
	*"lift finger FULLY"*) play lift ;;
	*"template saved"*) play done ;;
	esac
done
