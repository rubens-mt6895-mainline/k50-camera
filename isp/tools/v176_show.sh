#!/bin/bash
cd /tmp
grep -n "\[gf_irq\]\|\[gf_algo\]\|irq_type=\|sensor is broken\|invalid\|quality\|area\|clear count" v176.log | head -40
