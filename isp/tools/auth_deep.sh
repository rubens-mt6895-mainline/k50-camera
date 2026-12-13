#!/bin/bash
set -u
L=/tmp/auth3.log
echo "=== attempts: $(grep -c '=== ATTEMPT' $L) ==="
echo "=== algo/auth related lines ==="
grep -nE 'gf_algo_authenticate|match|Match|score|Score|quality|feature|overlap|template' $L | grep -vE 'loader' | head -40
