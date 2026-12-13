#!/bin/bash
set -u
L=/tmp/auth2.log
echo "=== all [ts] open lines ==="
grep -n '\[ts\] open' $L | head -40
echo "=== context 190..215 ==="
sed -n '190,215p' $L
echo "=== context 370..392 ==="
sed -n '370,392p' $L
