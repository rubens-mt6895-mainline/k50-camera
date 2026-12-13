#!/bin/bash
set -u
L=/tmp/auth3.log
echo "attempts: $(grep -c '=== ATTEMPT' $L)"
grep -nE '=== ATTEMPT|=== EXIT|matched=|UP status=|DOWN status=|GF_ERROR_NOT_MATCH|MATCH' $L | tail -30
