#!/bin/bash
# Device-side stream of the v187 press probe (run this via ssh).
set -u
tail -F /root/v187press.log 2>/dev/null | stdbuf -oL grep --line-buffered -E 'v187|PRESS detected|PGWATCH|image_quality|ENROLL status|tplcheck|1107|frame len'
