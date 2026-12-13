#!/bin/bash
L=/root/v192auth.log
echo "counts:"
echo "  success: $(grep -ac 'authenticate success' "$L")"
echo "  no-match: $(grep -ac 'no finger match' "$L")"
echo "  reject>0: $(grep -ac 'g_reject_num before = [1-9]' "$L")"
echo "  status=0x: $(grep -ac 'final status=0' "$L")"
echo "  frame=NONE: $(grep -ac 'frame=NONE' "$L")"
echo "--- last 40 of interesting ---"
grep -aE 'no finger match|authenticate success|g_reject_num before|frame=NONE|auth\] frame=' "$L" | tail -20
