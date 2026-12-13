#!/bin/bash
L=/root/v188_auth.log
tail -F "$L" 2>/dev/null | stdbuf -oL grep --line-buffered -E 'thr:auth|irq_type=0x00000002|irq_type=0x00000080|AUTHENTICATE\(arm\)|matched|match|1064|1006|EXIT|not match'
