#!/bin/bash
pkill -f q_probe.sh 2>/dev/null
pkill -f 'ta_host.v19' 2>/dev/null
echo killed
ls -l /tmp/pg2 2>/dev/null | head
ls -l /root/*.raw 2>/dev/null | head
