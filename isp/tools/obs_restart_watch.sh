#!/bin/bash
sed -i 's/seq 1 150/seq 1 900/' /root/obs_watch.sh
pkill -f 'obs_watch\.sh' 2>/dev/null
sleep 1
setsid nohup bash /root/obs_watch.sh </dev/null >/dev/null 2>&1 &
sleep 3
echo "=== watcher log head ==="
head -3 /root/obs_watch.log
echo "=== watcher process ==="
pgrep -af 'obs_watch\.sh' | head -3
echo "=== autolink one-shot (verbose) ==="
runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 python3 /root/obs_autolink.py --once --verbose 2>&1 | head -5
echo "=== pw-cli create-link ==="
runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 pw-cli help 2>&1 | grep -i 'create' | head -5
echo "=== obs dialog state ==="
tail -3 "/home/k50/.config/obs-studio/logs/$(ls -t /home/k50/.config/obs-studio/logs/ | head -1)"
echo DONE
