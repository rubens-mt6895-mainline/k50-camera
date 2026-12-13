#!/bin/bash
# v91 probe: retry the bring-up until the sensor DAC check passes, then let the
# TA drive the mode global (no host force / no seeded finger-down) and see if
# the sensor finally parks in its own finger-detect (FTD DOWN) mode.
L=/root/fp_v91_probe.log
R=/root/fp_v91_report.txt
: > "$L"; : > "$R"

cnt() {
  awk '/spi0.0/ {s=0;seen=0;
      for(i=1;i<=NF;i++){ if($i=="mt-eint") break;
        if(seen && $i ~ /^[0-9]+$/) s+=$i;
        if($i ~ /:$/) seen=1 }
      print s}' /proc/interrupts
}

export TA_NO_MODE_FORCE=1 TA_NO_IRQ_SEED=1 TA_VERBOSE_FRAMES=1
export TA_ROUND_MS=3000 TA_ARM_SETTLE_MS=1500 GOODIXTA_QUIET=1
export TA_STATE_FILE=/tmp/goodix-fp.state

echo "=== v91 probe start $(date +%T) (no finger on the sensor) ===" > "$R"
A=$(cnt)
timeout 45 /root/ta_host.v91 /opt/goodixta/ta/goodixfp.ta d >> "$L" 2>&1
B=$(cnt)

{
  echo "INT edges: $A -> $B  (delta $((B-A)) over ~45s; ~50/s = free-run, ~0 = parked)"
  C=$(cnt); sleep 5; D=$(cnt)
  echo "again after the daemon exited: +$((D-C)) edges / 5s"
  echo
  echo "--- bring-up / DAC retry lines ---"
  grep -a '^\[fp\]' "$L" | grep -a -e PRE_ENROLL -e SET_ACTIVE -e SCREEN_ON -e bring-up -e DAC -e WARNING -e daemon
  echo
  echo "--- markers ---"
  for k in "dac value is error" "dac is invalidity" "before set FTD DOWN" "set mode failed" \
           "find out current mode" "milan_switch_mode" "suspend_data_sampling" "irq_process" \
           "FDT_isTouchedByFinger" "milan_update_fdt_down_base" "milan_update_fdt_up_base" \
           "check_finger_up" "FINGER_NOT_LEAVE" "NEED_RESET" "get user id" "init failed" \
           "heavy recovery" "TOO_FAST" "valid_area" "image_quality"; do
    printf '%-30s %s\n' "$k" "$(grep -ac "$k" "$L")"
  done
  echo
  echo "--- status histogram ---"
  grep -ao 'status=[0-9]*' "$L" | sort | uniq -c | sort -rn
  echo "--- irq_type histogram ---"
  grep -ao 'irq_type=0x[0-9a-f]*' "$L" | sort | uniq -c | sort -rn
  echo
  echo "--- how many bring-up attempts ---"
  grep -ac 'PRE_ENROLL status' "$L"
  echo
  echo "--- tail ---"
  tail -25 "$L"
} >> "$R" 2>&1
