#!/bin/bash
# Measure the TRUE SOF rate at the IRQ entry, before any gating in the frame path.
#
# Context: the PLL registers are byte-identical to the vendor's and MCLK is
# confirmed 24 MHz, yet the frames we count arrive at ~13/s instead of ~30/s.
# Two very different explanations fit that:
#
#   (a) the sensor really emits SOF at 13/s  -> the sensor/PLL is the limit
#   (b) the sensor emits SOF at 30/s but our frame path (backpressure gate,
#       compose, apply) discards most of them -> the driver is the limit
#
# RUBENS-SOFRATE counts at the interrupt entry, so it answers which one it is.
# A dt_ms of ~33 between every 30 SOF means (b); ~75 means (a).
#
# Fix the sensor-parameter bug too: boot_cam.sh used to load the sensor with a
# bare `ins imx582`, so sensor parameters never arrived.  Use the patched
# script (isp/tools/boot_cam.sh) or set SENSOR_PARAMS.
set -u
B="p_kcq=1 p_vf_en=1 p_ccu_boot=0 p_vf_pre=0 p_vf_cq=0 p_vendson=1 p_vendson_wait=120 \
p_ufe_mode=1 p_p1_geo=1 p_win_mode=1 p_raw_extra=1 p_vendor_cq=1 p_fho_cq=0 \
p_fseq_write=2 p_imgo=1 p_imgo_bpp=10 p_imgo_stride=5040 p_imgo_xsize=4999 \
p_cqd_clr=1 p_cq_db=1 p_imgo_ctl_en=0x16015 p_gate_n=4 p_reclaim=1 p_rearm_using=1 \
p_fd_fifo=1 p_fifo_lag=0 p_fd_skip_hwseq=1 p_cq_rearm=1 p_tgdb_rearm=0 p_tgdb=2 \
p_tg_pin=0 p_force_inten=1 p_force_all=1 p_misc=0x80034 p_fbc_preclear=1 \
p_fbc_reclear=1 p_selfheal=0 p_buftrace=0 p_compose_low=8 p_compose_hi=4 \
p_fd_head=0 p_fd_safe_seq=1 p_stagger_off=1 p_sof_anystate=1 p_fifo_prefer=1 \
p_sof_rate=1"

ssh k50 'sync; echo 1 > /proc/sys/kernel/sysrq; echo b > /proc/sysrq-trigger' >/dev/null 2>&1
sleep 32
for i in $(seq 1 20); do ssh -o ConnectTimeout=5 -o BatchMode=yes k50 true 2>/dev/null && break; sleep 5; done

echo "== bringup with p_sof_rate=1"
timeout 90 ssh k50 "MODDIR=/root/pkg/mods STREAM=0 ISP_PARAMS='$B' sh /root/boot_cam.sh all >/tmp/sr.bringup 2>&1; \
  sleep 1; grep -c 'sensor driver' /tmp/sr.bringup"

echo "== stream for ~15 s and read the IRQ-entry SOF rate"
timeout 120 ssh k50 '
(timeout 60 /root/v4l2cap /dev/video4 40 4000 3000 BG10 6 /tmp/raw_ >/tmp/sr_raw.log 2>&1 &)
sleep 15
echo "--- RUBENS-SOFRATE (dt_ms is the time for 30 SOF):"
dmesg | grep RUBENS-SOFRATE | tail -4 | cut -c1-110
tail -1 /tmp/sr_raw.log'

echo
echo "== interpretation"
echo "  dt_ms ~= 1000 -> 30 SOF in 1 s   => 30 fps at the IRQ, driver is the limit"
echo "  dt_ms ~= 2200 -> 30 SOF in 2.2 s => 13.6 fps at the IRQ, sensor is the limit"
