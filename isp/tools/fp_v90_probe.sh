#!/bin/bash
# v90 probe: does letting the TA drive the mode global (no host force / no
# seeded finger-down) make it enter the sensor's own detect mode?
#   TA_NO_MODE_FORCE=1  -> host no longer writes [0x982790]=2
#   TA_NO_IRQ_SEED=1    -> host no longer seeds irq_type=2 (finger down)
L=/root/fp_v90_probe.log
R=/root/fp_v90_report.txt
: > "$L"; : > "$R"

cnt() {
  awk '/spi0.0/ {s=0;seen=0;
      for(i=1;i<=NF;i++){ if($i=="mt-eint") break;
        if(seen && $i ~ /^[0-9]+$/) s+=$i;
        if($i ~ /:$/) seen=1 }
      print s}' /proc/interrupts
}

export TA_NO_MODE_FORCE=1 TA_NO_IRQ_SEED=1 TA_VERBOSE_FRAMES=1
export TA_ROUND_MS=2000 TA_ARM_SETTLE_MS=1500 GOODIXTA_QUIET=1
export TA_STATE_FILE=/tmp/goodix-fp.state

echo "=== v90 probe start $(date +%T) (no finger on the sensor) ===" > "$R"
A=$(cnt)
timeout 35 /root/ta_host.v90 /opt/goodixta/ta/goodixfp.ta d >> "$L" 2>&1
B=$(cnt)

{
  echo "INT edges: $A -> $B  (delta $((B-A)) over ~35s; ~50/s means free-run, ~0 means parked)"
  echo
  echo "--- loader banner (which patch set this build carries) ---"
  grep -a '^\[loader\]' "$L"
  echo
  echo "--- now: (no finger) idle INT rate ---"
  C=$(cnt); sleep 5; D=$(cnt)
  echo "after the daemon exited: +$((D-C)) edges / 5s"
  echo
  echo "--- markers ---"
  for k in "find out current mode" "milan_switch_mode" "suspend_data_sampling" \
           "irq_process" "FDT_isTouchedByFinger" "dac value is error" "NEED_RESET" \
           "get user id" "init failed" "heavy recovery" "gf_data_process_init"; do
    printf '%-26s %s\n' "$k" "$(grep -ac "$k" "$L")"
  done
  echo
  echo "--- status histogram ---"
  grep -ao 'status=[0-9]*' "$L" | sort | uniq -c | sort -rn
  echo "--- irq_type histogram ---"
  grep -ao 'irq_type=0x[0-9a-f]*' "$L" | sort | uniq -c | sort -rn
  echo
  echo "--- tail of the run ---"
  tail -30 "$L"
} >> "$R" 2>&1
