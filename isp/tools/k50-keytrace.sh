#!/bin/bash
# k50-keytrace.sh -- 抓原始输入事件，找出谁在发删除/退格键
# 用 python3 直接读 /dev/input/event*（系统无 evtest），按 struct input_event 解析，
# 只打印 KEY 类事件，并标注设备名与键码。同时记录每秒事件速率，便于发现"狂发"模式。
PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
LOG=/var/log/k50-keytrace.log

exec python3 - "$LOG" <<'PY'
import sys, os, struct, time, select, glob

log_path = sys.argv[1]

KEY_NAMES = {
    1: "ESC", 2: "1", 14: "BACKSPACE", 15: "TAB", 16: "Q", 17: "W", 18: "E", 19: "R",
    20: "T", 21: "Y", 22: "U", 23: "I", 24: "O", 25: "P", 28: "ENTER", 29: "LEFTCTRL",
    42: "LEFTSHIFT", 46: "C", 48: "B", 50: "M", 54: "RIGHTSHIFT", 56: "LEFTALT",
    57: "SPACE", 96: "KPENTER", 102: "HOME", 103: "UP", 104: "PAGEUP", 105: "LEFT",
    106: "RIGHT", 107: "END", 108: "DOWN", 109: "PAGEDOWN", 110: "INSERT", 111: "DELETE",
    114: "VOLUMEDOWN", 115: "VOLUMEUP", 116: "POWER", 119: "PAUSE", 125: "LEFTMETA",
    127: "COMPOSE", 139: "MENU", 158: "BACK", 172: "HOMEPAGE", 217: "SEARCH",
    240: "UNKNOWN", 248: "MICMUTE",
}
# 打印机/笔电常见的"删除相关"键：退格、删除
DANGER = {14, 111}

def dev_name(path):
    try:
        base = os.path.basename(path)
        # /sys/class/input/eventN/device/name
        with open("/sys/class/input/%s/device/name" % base) as f:
            return f.read().strip()
    except Exception:
        return "?"

def open_devs():
    devs = {}
    for p in sorted(glob.glob("/dev/input/event*")):
        try:
            fd = os.open(p, os.O_RDONLY | os.O_NONBLOCK)
            devs[fd] = (p, dev_name(p))
        except Exception as e:
            pass
    return devs

def log(msg):
    with open(log_path, "a") as f:
        f.write("%s %s\n" % (time.strftime("%Y-%m-%d %H:%M:%S"), msg))

log("=== keytrace start pid=%d ===" % os.getpid())
devs = open_devs()
log("监听设备: " + ", ".join("%s(%s)" % (p, n) for p, n in devs.values()))

# struct input_event: timeval(2L or 2Q) + type(H) + code(H) + value(i)
# arm64 上 timeval 是 long*2 = 16 字节，加 2+2+4 = 24 字节
EVENT_SIZE = 24
FMT = "qqHHi"

counts = {}
last_report = time.time()

while True:
    try:
        r, _, _ = select.select(list(devs.keys()), [], [], 1.0)
    except Exception:
        devs = open_devs()
        continue
    for fd in r:
        try:
            data = os.read(fd, EVENT_SIZE * 64)
        except BlockingIOError:
            continue
        except Exception:
            path = devs.get(fd, ("?", "?"))[0]
            log("设备读取失败(重开): %s" % path)
            devs = open_devs()
            continue
        path, name = devs.get(fd, ("?", "?"))
        n = len(data) // EVENT_SIZE
        for i in range(n):
            chunk = data[i*EVENT_SIZE:(i+1)*EVENT_SIZE]
            if len(chunk) < EVENT_SIZE:
                break
            sec, usec, etype, code, value = struct.unpack(FMT, chunk)
            if etype != 1:          # EV_KEY
                continue
            if value == 0:          # 只记按下/重复；0=抬起
                continue
            counts[(name, code)] = counts.get((name, code), 0) + 1
            kn = KEY_NAMES.get(code, "KEY_%d" % code)
            mark = " <<< 删除类" if code in DANGER else ""
            log("KEY 设备=%-28s 键=%-12s code=%-4d value=%d%s" % (name[:28], kn, code, value, mark))

    # 每 10 秒汇总一次按键速率
    now = time.time()
    if now - last_report >= 10:
        last_report = now
        if counts:
            top = sorted(counts.items(), key=lambda kv: -kv[1])[:8]
            log("汇总(近10s): " + "; ".join("%s/%s×%d" % (n[:14], KEY_NAMES.get(c, str(c)), v) for (n, c), v in top))
            counts.clear()
PY
