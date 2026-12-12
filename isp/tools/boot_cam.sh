#!/bin/sh
# Bring the camera stack up on a FRESH boot (new base, Debian 13 / ci kernel).
# Order matters: rails -> power ICs -> overlay -> sensor -> ISP.
set -u
M=${M:-/root/pkg/mods}
G=/root/gpiotoolG
K=/root/k50cam
W=${W:-4000}
ISP_PARAMS=${ISP_PARAMS:-}   # e.g. "p_tg_sen=0x06010021 p_geom_auto=0"
SENSOR_PARAMS=${SENSOR_PARAMS:-}   # e.g. "p_sensor_mult=0xF0"
H=${H:-3000}
FMT=${FMT:-0x3007}   # media-bus code: 0x3007 = BG10 (vendor), 0x300f = BG12
FCC=${FCC:-BG10}    # v4l2 fourcc for the capture node
log() { echo "[boot_cam] $*"; }

ins() {
	m=$1
	mu=$(echo "$m" | tr '-' '_')          # /proc/modules uses underscores
	if grep -q "^${mu} " /proc/modules; then log "have $m"; return 0; fi
	insmod "$M/$m.ko" || { log "FAIL insmod $m"; return 1; }
	log "ins $m ok"
}

log "== 1. media deps"
for m in mc videodev v4l2-async v4l2-fwnode v4l2-cci \
	 videobuf2-common videobuf2-memops videobuf2-v4l2 videobuf2-dma-contig videobuf2-vmalloc; do
	ins "$m" || exit 1
done

log "== 2. camera platform drivers"
for m in mtk-cam-plat-util mtk-cam-plat-mt6895 k50-isp-shim mtk-ccd-rpmsg mtk-ccd; do
	ins "$m" || exit 1
done

log "== 3. rails (gpio) + power IC"
for p in 149 20 159 158 164; do "$G" "$p" 1 >/dev/null 2>&1; done
sleep 0.2
# reset must be PULSED: hold low 60ms then release.  Each write spawns a
# holder daemon; kill it via its pidfile before the next write or the second
# write hits EBUSY (learned 2026-11-03).
"$G" 155 0 >/dev/null 2>&1; sleep 0.06
[ -f /tmp/gpiotoolG_155.pid ] && kill "$(cat /tmp/gpiotoolG_155.pid)" 2>/dev/null; sleep 0.1
"$G" 155 1 >/dev/null 2>&1
i2ctransfer -y 11 w2@0x35 0x0a 0x18 2>/dev/null
i2ctransfer -y 11 w2@0x35 0x09 0x2c 2>/dev/null
i2ctransfer -y 11 w2@0x35 0x03 0x7f 2>/dev/null
sleep 0.05
log "fan53870 pwr=$(i2ctransfer -y 11 w1@0x35 0x03 r1 2>/dev/null | tail -1)"

log "== 4. mclk mux (GPIO152 -> CMMCLK2)"
echo "GPIO152 func1" > /sys/kernel/debug/pinctrl/10005000.pinctrl-pinctrl_paris/pinmux-select 2>/dev/null
log "pinmux rc=$?"

log "== 5. overlay (camsys + sensor + pinctrl, one dtbo)"
ins k50cam-ovl || exit 1
for n in camisp@1a000000 cam_raw_a@1a030000 seninf_top@1a010000; do
	[ -e "/proc/device-tree/soc@0/$n" ] && log "dt $n ok" || log "dt $n MISSING"
done

log "== 5b. path-A fake dvfs-vmm (k50-vmm-stub)"
ins k50-vmm-stub || exit 1

log "== 6. sensor"
# K50 (12-12): the sensor needs its own parameters.  It used to be loaded with
# a bare `ins imx582`, so p_sensor_mult and friends never reached the module and
# every "the multiplier cannot be changed" reading was really just the table
# value.  ISP_PARAMS only ever went to mtk-cam-isp.ko.
if [ -n "${SENSOR_PARAMS:-}" ]; then
	insmod "$M/imx582.ko" $SENSOR_PARAMS || { log "FAIL insmod imx582 ($SENSOR_PARAMS)"; exit 1; }
	log "ins imx582 ok ($SENSOR_PARAMS)"
else
	ins imx582 || exit 1
fi
sleep 1
log "sensor driver: $(readlink /sys/bus/i2c/devices/10-0010/driver 2>/dev/null)"

log "== 7. ISP"
if [ -n "$ISP_PARAMS" ]; then
	insmod /root/pkg/mods/mtk-cam-isp.ko $ISP_PARAMS || exit 1
else
	ins mtk-cam-isp || exit 1
fi
sleep 2
log "videos=$(ls /sys/class/video4linux 2>/dev/null | wc -l) subdevs=$(ls /sys/class/video4linux 2>/dev/null | grep -c subdev)"
log "bind=$(dmesg | grep -c 'master_bind success')"

log "== 8. graph: keep only seninf-2"
# Resolve subdev paths by NAME: numbering shifts depending on whether the
# sensor registered (6 subdevs with sensor, 5 without) -- never hardcode.
sd_of() {
	for d in /sys/class/video4linux/v4l-subdev*; do
		[ "$(cat "$d/name" 2>/dev/null)" = "$1" ] && { basename "$d" | sed 's/^/\/dev\//'; return; }
	done
}
vnode_of() {
	for d in /sys/class/video4linux/video*; do
		[ "$(cat "$d/name" 2>/dev/null)" = "$1" ] && { basename "$d" | sed 's/^/\/dev\//'; return; }
	done
}
MAIN=$(vnode_of "mtk-cam raw-0 main-stream")
MAIN=${MAIN:-/dev/video4}
SENINF=$(sd_of seninf-2)
RAWS=$(sd_of "mtk-cam raw-0")
# The sensor subdev name carries its i2c address ("imx582 10-0010"); match by
# prefix so a probe at another address still works.
SENSOR=$(sd_of "imx582 10-0010")
if [ -z "$SENSOR" ]; then
	for d in /sys/class/video4linux/v4l-subdev*; do
		case "$(cat "$d/name" 2>/dev/null)" in
		imx582*) SENSOR=$(basename "$d" | sed 's/^/\/dev\//'); break ;;
		esac
	done
fi
log "nodes: main=$MAIN seninf=$SENINF raw=$RAWS sensor=$SENSOR"
$K linkonly /dev/media0 seninf-2 2>&1 | tail -3
# Sensor first: its set_fmt picks the nearest mode (mode[1] = 4000x3000),
# and the per-frame req work later re-applies it from seninf anyway.
[ -n "$SENSOR" ] && $K subfmt "$SENSOR" 0 "$W" "$H" "$FMT"
[ -n "$SENINF" ] && { $K subfmt "$SENINF" 0 "$W" "$H" "$FMT"; $K subfmt "$SENINF" 1 "$W" "$H" "$FMT"; }
[ -n "$RAWS" ] && $K subfmt "$RAWS" 0 "$W" "$H" "$FMT"

log "== 9. stream $MAIN $FCC ($FMT)"
if [ "${STREAM:-1}" = "1" ]; then
  timeout 60 $K stream "$MAIN" /tmp/ms.bin "$W" "$H" "$FCC" 6 1 2>&1 | tail -12
else
  log "   STREAM=0, skipped"
fi
log "== done"
