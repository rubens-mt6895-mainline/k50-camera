#!/usr/bin/env bash
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
ssh $SSHOPTS "$DEV" 'for c in pw-play wpctl aplay paplay speaker-test sox ffmpeg python3; do printf "%-12s %s\n" "$c" "$(command -v $c || echo -)"; done; echo ---; ls /usr/share/sounds 2>/dev/null | head; echo ---; su k50 -c "XDG_RUNTIME_DIR=/run/user/1000 wpctl status 2>&1 | head -8"'
