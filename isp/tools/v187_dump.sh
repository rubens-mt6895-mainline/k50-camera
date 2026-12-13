#!/bin/bash
set -u
LOG=/root/v187press.log
sed -n '700,760p' "$LOG"
