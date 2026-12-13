#!/bin/bash
# K50 wifi 自愈看门狗（k50-wifi-watchdog.timer 每 60 s 跑一次）
#
# 设计依据（2026-10-21 实测两种真实故障形态）：
#   形态 A：wlan0 无 IPv4 且 state=disconnected/failed/unavailable -> 直接按优先级重连
#   形态 B：state=60 "connecting (need authentication)" —— NM 在 4way_handshake 掉线后
#           进入 need-auth 并向 secret agent 索要密码，而本机没有 agent，
#           NM 会**永远停在这个状态不再重试**（开机那次就是这样假死，
#           之后被误判成 "no-secrets / association took too long"）。
#           -> 必须由看门狗用 keyfile 里的 PSK 主动 nmcli up 顶上去。
#   形态 C：state 停在 connecting/associating -> 给 2 轮（约 2 min）宽限，仍不动手就介入。
set -u

TAG=k50-wifi-watchdog
log() { logger -t "$TAG" -- "$*"; echo "[$TAG] $*"; }

# BT_COEX_GUARD ---- 2026-10-21 事故：wifi 复位时 conninfra 把 BT 芯片断电，fops 永久 CLOSED。
# 对策：复位 wifi 前若 BT 上有活动连接，先干净 power off；复位后 power on 并检查通道是否还活着。
BT_TOUCHED=0
bt_guard_off() {
    n=$(bluetoothctl devices Connected 2>/dev/null | grep -c '^Device' || true)
    if [ "${n:-0}" -gt 0 ]; then
        log "BT 有 $n 个活动连接，先干净关闭再复位 wifi（规避 conninfra 共存冲突）"
        if btmgmt --index 0 power off >/dev/null 2>&1; then
            BT_TOUCHED=1
            sleep 1
        else
            log "btmgmt power off 失败，继续（可能有风险）"
        fi
    fi
}
bt_guard_restore() {
    if [ "$BT_TOUCHED" -eq 1 ]; then
        btmgmt --index 0 power on >/dev/null 2>&1
        sleep 2
    fi
    if dmesg 2>/dev/null | tail -60 | grep -q 'fops is not open'; then
        log "警告：BT 通道已失效（btmtk fops not open），尝试重启 bluetooth"
        systemctl restart bluetooth >/dev/null 2>&1
        sleep 3
        if dmesg 2>/dev/null | tail -30 | grep -q 'fops is not open'; then
            log "严重：BT 通道无法软恢复，需要重启设备（蓝牙已不可用）"
        else
            log "BT 通道已恢复"
        fi
    fi
}
# BT_COEX_GUARD_END

IFACE=${K50_WW_IFACE:-wlan0}
PRIMARY=${K50_WW_PRIMARY:-tenda-5}
FALLBACK=${K50_WW_FALLBACK:-tenda-2}
STAMP=/run/k50-wifi-watchdog.connecting
MAX_SKIP=2

force=0
[ "${1:-}" = "--force" ] && force=1

if [ "$force" -eq 0 ] && ip -4 -o addr show "$IFACE" 2>/dev/null | grep -q 'inet '; then
    rm -f "$STAMP"
    exit 0
fi

state=$(nmcli -t -f GENERAL.STATE device show "$IFACE" 2>/dev/null | cut -d: -f2-)

case "$state" in
    *"need authentication"*|*need-auth*)
        log "$IFACE 卡在要密码（$state），用 keyfile 的 PSK 强推"
        ;;
    *connecting*|*associating*|*configuring*)
        n=$(cat "$STAMP" 2>/dev/null || echo 0)
        n=$((n + 1))
        echo "$n" > "$STAMP"
        if [ "$n" -le "$MAX_SKIP" ]; then
            log "$IFACE 正在协商（$state，第 $n 轮），本轮不插手"
            exit 0
        fi
        log "$IFACE 连续 $n 轮停在协商态（$state），判定卡死，介入"
        ;;
    *)
        log "$IFACE 无 IPv4（state=${state:-unknown}），开始自愈"
        ;;
esac

bt_guard_off

for conn in "$PRIMARY" "$FALLBACK"; do
    if ! nmcli -t -f NAME connection show 2>/dev/null | cut -d: -f1 | grep -qx "$conn"; then
        log "配置 $conn 不存在，跳过"
        continue
    fi
    log "尝试连接 $conn"
    nmcli connection up "$conn" >/dev/null 2>&1
    sleep 5
    if ip -4 -o addr show "$IFACE" 2>/dev/null | grep -q 'inet '; then
        ip4=$(ip -4 -o addr show "$IFACE" | awk '{print $4}' | head -1)
        log "已恢复：$conn ($ip4)"
        rm -f "$STAMP"
        bt_guard_restore
        exit 0
    fi
    log "$conn 未拿到 IPv4"
done

log "本轮两次尝试均失败，60 s 后再试"
bt_guard_restore
exit 0
