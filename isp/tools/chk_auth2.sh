#!/bin/bash
set -u
L=/tmp/auth2.log
echo "add-the-finger lines: $(grep -c 'add the finger' $L)"
echo "finger list lines : $(grep -c 'finger list@' $L)"
echo "enumerate fids    : $(grep -c 'enumerate fids' $L)"
grep -n 'add the finger' $L | head
grep -n 'enumerate fids' $L | head
grep -n 'gf_fingerlist_add' $L | head
