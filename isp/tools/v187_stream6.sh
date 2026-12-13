#!/bin/bash
# Device-side milestone stream for the v187 6-press run.
L=/root/v187_6.log
tail -F "$L" 2>/dev/null | stdbuf -oL grep --line-buffered -E 'press finger|PRESS detected|PGWATCH: timeout|image_quality|ENROLL status|tplcheck|finger list@|SAVE final|POST_ENROLL status|v187 pre-capture'
