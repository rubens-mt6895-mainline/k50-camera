#!/bin/bash
# v4 2026-10-10
#  = v2（温和回连：每轮只对一个设备尝试一次；单设备失败 3 次退避 10 分钟）
#  + v1 的自愈（v2 漏掉了）：检测到“死状态”持续 2 轮就重启一次 bluetoothd 重载 LE 键，10 分钟最多一次。
#  + 同一设备名只保留地址最大（=最新配对）的那个：Logitech 每次重配对末字节 +1（FB→FC→FD、7F→80→81），
#    旧地址的 bond 永远连不上，去试它纯属浪费（原来 4 个地址里 2 个是死的）。
#
# 病根（2026-10-10 journal 实证）：bluetoothd 早于 MTK 控制器就绪启动时会打印
#   "Failed to set mode: Not Supported (0x0c)" 并且跳过 load_ltks() ⇒ 5 个 LE 设备退化成
#   Paired:no ⇒ 回连被拒（HCI 0x0e / bonding_attempt_complete status 0xe）且 KDE 弹
#   “设备未信任，是否信任”。重启 bluetoothd 后 load_ltks() hci0 keys 5 即恢复。
# 两种死状态：① Paired: no  ② Connected: yes 但没有对应输入节点（HOG 没拉起来）。
# 开机那份修复在 k50-bt-up.sh；这里是运行期保底。
PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
logger -t bt-hid-autoconnect "v4 started"
POLL=10; FAIL_LIMIT=3; BACKOFF=600; BAD_LIMIT=2; HEAL_COOLDOWN=600
declare -A FAIL NEXT
bad=0; last_heal=0
input_node_present() { grep -qF "N: Name=\"$1\"" /proc/bus/input/devices 2>/dev/null; }

while true; do
  sleep "$POLL"
  systemctl is-active --quiet bluetooth || continue
  now=$(date +%s)
  btmgmt -i hci0 connectable on >/dev/null 2>&1
  devs=$(timeout 10 bluetoothctl devices Trusted 2>/dev/null | awk '{print $2}')

  # ---------- 收集“已配对 + 是输入设备”的条目，并按设备名只保留最新地址 ----------
  entries=""
  for addr in $devs; do
    info=$(timeout 10 bluetoothctl info "$addr" 2>/dev/null)
    echo "$info" | grep -qE "Icon: input-(mouse|keyboard|gaming)" || continue
    name=$(echo "$info" | sed -n 's/^[[:space:]]*Name: //p' | head -1)
    [ -z "$name" ] && name="?"
    paired=$(echo "$info" | grep -c "Paired: yes")
    entries="$entries${addr}|${name}|${paired}"$'\n'
  done

  # ---------- 死状态检测（只看最新地址） ----------
  dead=""
  while IFS='|' read -r addr name paired; do
    [ -z "$addr" ] && continue
    # 同名的更旧地址（地址更小）跳过
    newer=0
    while IFS='|' read -r oaddr oname opaired; do
      [ -z "$oaddr" ] && continue
      if [ "$oname" = "$name" ] && [[ "$oaddr" > "$addr" ]]; then newer=1; break; fi
    done <<< "$entries"
    [ "$newer" = 1 ] && continue
    if [ "$paired" = 0 ]; then dead="$addr(paired=no)"; break; fi
    if timeout 10 bluetoothctl info "$addr" 2>/dev/null | grep -q "Connected: yes" \
       && ! input_node_present "$name"; then dead="$addr(no-input-node)"; break; fi
  done <<< "$entries"

  if [ -n "$dead" ]; then
    bad=$((bad + 1))
    logger -t bt-hid-autoconnect "dead state $bad/$BAD_LIMIT: $dead"
    if [ "$bad" -ge "$BAD_LIMIT" ]; then
      if [ $((now - last_heal)) -ge "$HEAL_COOLDOWN" ]; then
        logger -t bt-hid-autoconnect "self-heal: restarting bluetooth (LE bond reload) because $dead"
        systemctl try-restart bluetooth
        sleep 10
        btmgmt -i hci0 le on >/dev/null 2>&1
        btmgmt -i hci0 connectable on >/dev/null 2>&1
        last_heal=$(date +%s); bad=0
        FAIL=(); NEXT=()
        continue
      fi
      bad=$((bad - 1))
    fi
  else
    bad=0
  fi

  # ---------- 温和回连：每轮最多对一个“最新地址”尝试一次 ----------
  while IFS='|' read -r addr name paired; do
    [ -z "$addr" ] && continue
    [ "$paired" = 0 ] && continue
    newer=0
    while IFS='|' read -r oaddr oname opaired; do
      [ -z "$oaddr" ] && continue
      if [ "$oname" = "$name" ] && [[ "$oaddr" > "$addr" ]]; then newer=1; break; fi
    done <<< "$entries"
    [ "$newer" = 1 ] && continue
    if timeout 10 bluetoothctl info "$addr" 2>/dev/null | grep -q "Connected: yes"; then
      FAIL[$addr]=0; NEXT[$addr]=0; continue
    fi
    [ "${NEXT[$addr]:-0}" -gt "$now" ] && continue
    logger -t bt-hid-autoconnect "connecting $addr fail=${FAIL[$addr]:-0}"
    timeout 25 bluetoothctl connect "$addr" >/dev/null 2>&1
    if timeout 10 bluetoothctl info "$addr" 2>/dev/null | grep -q "Connected: yes"; then
      FAIL[$addr]=0; NEXT[$addr]=0; logger -t bt-hid-autoconnect "connected $addr"
    else
      FAIL[$addr]=$(( ${FAIL[$addr]:-0} + 1 ))
      if [ "${FAIL[$addr]}" -ge "$FAIL_LIMIT" ]; then
        NEXT[$addr]=$(( now + BACKOFF )); FAIL[$addr]=0
        logger -t bt-hid-autoconnect "backoff 10min: $addr"
      fi
    fi
    break
  done <<< "$entries"
done
