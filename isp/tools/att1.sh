#!/bin/bash
L=/root/authloop.log
awk '/attempt 1\/6/,/attempt 2\/6/' "$L" | grep -aE 'press|frame len=|irq_type=|authenticate|get user id|no match|\[dbg\]|ENROLL|errno' | head -30
