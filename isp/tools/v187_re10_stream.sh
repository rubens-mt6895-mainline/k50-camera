#!/bin/bash
L=/root/v187_re10.log
tail -F "$L" 2>/dev/null | stdbuf -oL grep --line-buffered -E 'press finger|PRESS detected|PGWATCH: timeout|ENROLL status|tplcheck|finger list@|SAVE final|POST_ENROLL status|==='
