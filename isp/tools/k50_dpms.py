#!/usr/bin/env python3
"""k50_dpms.py — 直接用 Wayland 线协议调用 KWin 的 org_kde_kwin_dpms（无需 pywayland / 无需编译）。

背景：K50 上 KWin 已暴露 org_kde_kwin_dpms_manager 全局（WAYLAND_DEBUG 实测），
KWin 侧实现是 KWaylandServer::DpmsManagerInterface -> KWin::DrmOutput::setDpmsMode()，
也就是真正走 DRM 连接器 DPMS（会关面板电源轨 vrf18/vibr，见 docs/project_memory.md §3）。
而 powerdevil 的 DPMSControl 动作在本机不实例化（libkscreen 的 WaylandDpmsHelper 报不支持），
所以这个脚本自己发协议。

用法：
  k50_dpms.py probe            列出全局 + 每个 wl_output 的 DPMS 支持情况（不动屏）
  k50_dpms.py off              关屏，保持 3 秒后自动开屏
  k50_dpms.py cycle <秒>       关屏 N 秒后自动开屏（默认 4，自恢复）
  k50_dpms.py hold <秒>        先开屏，然后保持连接 <秒> 监听事件（观察 KWin 是否因输入自己唤醒）
  k50_dpms.py off-exit         发 Off 后立即退出（验证客户端断开后 KWin 是否复原）
  k50_dpms.py daemon           常驻：持有连接 + 监听电源键（按下=锁屏+关屏 / 再按=开屏）
  k50_dpms.py toggle           叫守护进程切换屏幕（SIGUSR1：亮→锁屏+关屏 / 灭→开屏）
  k50_dpms.py sig-on           叫守护进程强制开屏（SIGUSR2）

重要：KWin 在客户端断开时会自动把 DPMS 恢复成 On，所以"息屏持续"必须由常驻进程持有连接。
"""

import os
import select
import signal
import socket
import struct
import sys
import time

RUNTIME = os.environ.get("XDG_RUNTIME_DIR", "/run/user/1000")
SOCK_PATH = os.path.join(RUNTIME, os.environ.get("WAYLAND_DISPLAY", "wayland-0"))
PID_PATH = os.environ.get("K50_DPMS_PID", "/run/k50-dpms.pid")
FLAGS = {"toggle": 0, "on": 0}
MODE_NAME = {0: "On", 1: "Standby", 2: "Suspend", 3: "Off"}
INPUT_DEVICES = ("/dev/input/event2", "/dev/input/event0")   # mtk-spmi-keys(有 KEY_POWER), mtk-kpd
KEYNAME = {115: "VOLUMEUP", 116: "POWER", 114: "VOLUMEDOWN", 158: "BACK", 102: "HOME"}


class Conn:
    def __init__(self, path):
        self.s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.s.connect(path)
        self.nid = 2
        self.buf = b""
        self.globals = {}          # name -> (interface, version)
        self.outputs = {}          # name -> obj id
        self.dpms_by_obj = {}      # dpms obj id -> output name
        self.supported = {}        # output name -> bool
        self.mode = {}             # output name -> mode
        self.log = []
        self.reg = None

    # ---- 基础 ----
    def new_id(self):
        i = self.nid
        self.nid += 1
        return i

    def send(self, oid, op, args=b""):
        n = 8 + len(args)
        self.s.sendall(struct.pack("<II", oid, (n << 16) | op) + args)

    @staticmethod
    def wstr(s):
        b = s.encode() + b"\0"
        return struct.pack("<I", len(b)) + b + b"\0" * ((-len(b)) % 4)

    def pump(self, timeout=0.5):
        """读一批事件；解析并记录，返回解析到的事件数。"""
        r, _, _ = select.select([self.s], [], [], timeout)
        if not r:
            return 0
        chunk = self.s.recv(65536)
        if not chunk:
            raise EOFError("wayland connection closed by compositor")
        self.buf += chunk
        n = 0
        while len(self.buf) >= 8:
            oid, hdr = struct.unpack("<II", self.buf[:8])
            size, op = hdr >> 16, hdr & 0xFFFF
            if size < 8 or len(self.buf) < size:
                break
            body = self.buf[8:size]
            self.buf = self.buf[size:]
            self.handle(oid, op, body)
            n += 1
        return n

    def handle(self, oid, op, body):
        if oid == self.reg and op == 0:               # wl_registry.global
            name, = struct.unpack_from("<I", body, 0)
            ln, = struct.unpack_from("<I", body, 4)
            iface = body[8:8 + ln - 1].decode()
            ver, = struct.unpack_from("<I", body, 8 + ((ln + 3) // 4) * 4)
            self.globals[name] = (iface, ver)
            self.log.append("global #%d %s v%d" % (name, iface, ver))
        elif oid in self.dpms_by_obj:                 # org_kde_kwin_dpms 事件
            out = self.dpms_by_obj[oid]
            if op == 0:                               # supported(u)
                val, = struct.unpack_from("<I", body, 0)
                self.supported[out] = bool(val)
                self.log.append("dpms[%s].supported = %d" % (out, val))
            elif op == 1:                             # mode(u)
                val, = struct.unpack_from("<I", body, 0)
                self.mode[out] = val
                self.log.append("dpms[%s].mode = %s(%d)" % (out, MODE_NAME.get(val, "?"), val))
            elif op == 2:                             # done()
                self.log.append("dpms[%s].done" % out)
        elif op == 0 and len(body) == 4:              # wl_callback.done
            self.log.append("callback.done")

    def flush(self, want=1, timeout=1.0, extra=0.3):
        """收事件直到满足条件/超时。"""
        deadline = time.time() + timeout
        got = 0
        while time.time() < deadline:
            got += self.pump(0.2)
            if got >= want:
                # 再收一点，凑齐同一批
                deadline = min(deadline, time.time() + extra)
        return got

    # ---- 协议流程 ----
    def connect_registry(self):
        self.reg = self.new_id()
        self.send(1, 1, struct.pack("<I", self.reg))          # wl_display.get_registry
        cb = self.new_id()
        self.send(1, 0, struct.pack("<I", cb))                # wl_display.sync
        self.flush(timeout=1.0)
        return self.globals

    def bind(self, name, iface, version):
        oid = self.new_id()
        self.send(self.reg, 0,
                  struct.pack("<I", name) + self.wstr(iface) + struct.pack("<II", version, oid))
        return oid

    def setup_dpms(self):
        """绑定 manager 和所有 wl_output，返回 {output 名: dpms obj}"""
        self.connect_registry()
        mgr_name = next((n for n, (i, v) in self.globals.items()
                         if i == "org_kde_kwin_dpms_manager"), None)
        if mgr_name is None:
            raise SystemExit("KWin 没有暴露 org_kde_kwin_dpms_manager")
        mgr = self.bind(mgr_name, "org_kde_kwin_dpms_manager", 1)
        outs = [(n, v) for n, (i, v) in self.globals.items() if i == "wl_output"]
        for idx, (n, ver) in enumerate(outs):
            oid = self.bind(n, "wl_output", min(ver, 2))
            label = "wl_output#%d" % idx
            self.outputs[label] = oid
            dpms_id = self.new_id()
            self.dpms_by_obj[dpms_id] = label
            self.send(mgr, 0, struct.pack("<II", dpms_id, oid))   # get_dpms(new_id, output)
        self.flush(timeout=1.5)
        return self.outputs

    def set_mode(self, mode, only_supported=True):
        n = 0
        for label, oid in self.outputs.items():
            dpms_id = next((d for d, l in self.dpms_by_obj.items() if l == label), None)
            if dpms_id is None:
                continue
            if only_supported and not self.supported.get(label, False):
                print("  %s: 不支持 DPMS，跳过" % label)
                continue
            self.send(dpms_id, 0, struct.pack("<I", mode))        # org_kde_kwin_dpms.set(mode)
            n += 1
        return n


def rails():
    """读面板电源轨状态（判据：真关屏时 vrf18/vibr 应 off）"""
    out = []
    try:
        with open("/sys/kernel/debug/regulator/regulator_summary") as fh:
            for line in fh:
                if "vrf18" in line or "mt6368_vibr" in line or "dsi.1" in line:
                    out.append(line.rstrip())
    except Exception as exc:                                   # noqa: BLE001
        out.append("regulator_summary 读取失败: %s" % exc)
    return out


def show_rails(tag):
    print("---- 面板轨 [%s] ----" % tag)
    for line in rails():
        print("   " + line)


def write_state(path, value):
    try:
        with open(path, "w") as fh:
            fh.write("%d %s\n" % (int(time.time()), value))
    except OSError:
        pass


def session_locked():
    """返回 True/False；无法判定（没有图形会话）返回 None。"""
    try:
        out = os.popen("loginctl show-session 1 -p LockedHint -p State 2>/dev/null").read()
    except Exception:                                          # noqa: BLE001
        return None
    if "LockedHint=yes" in out:
        return True
    if "LockedHint=no" in out:
        return False
    return None


def set_mode_confirmed(c, mode, timeout=1.5, tries=3):
    """发 DPMS 请求并等 KWin 的 mode 事件确认（KWin 有时会静默吞掉请求）。返回是否确认。"""
    for attempt in range(tries):
        c.set_mode(mode)
        deadline = time.time() + timeout
        while time.time() < deadline:
            c.pump(0.2)
            if c.mode and all(v == mode for v in c.mode.values()):
                return True
        if attempt + 1 < tries:
            print("  set(%s) 未在 %.1fs 内被 KWin 确认，重试..." % (MODE_NAME.get(mode, mode), timeout),
                  flush=True)
    return False


def do_toggle(c, off, state_path):
    """屏幕亮 -> 锁屏+关屏；屏幕灭 -> 开屏。返回新的 off 状态。

    真机实测（2026-10-06）：刚执行 loginctl lock-sessions 时，kscreenlocker 起来会唤醒一次输出，
    此刻发 DPMS Off 会被 KWin 静默吞掉（无 mode 事件、面板仍然亮）。所以顺序必须是
    等锁生效 → 等 greeter 就绪 → 再关屏 → 关后复核，必要时重试。
    """
    if off:
        set_mode_confirmed(c, 0)
        write_state(state_path, "on")
        print("==> 唤醒（开屏）", flush=True)
        return False

    os.system("loginctl lock-sessions >/dev/null 2>&1")
    for _ in range(25):                       # 等锁真正生效（最多 5 秒）
        if session_locked() is True:
            break
        time.sleep(0.2)
    time.sleep(1.2)                           # 让 greeter 完全就绪
    for attempt in range(4):
        set_mode_confirmed(c, 3, timeout=1.5)
        time.sleep(1.2)
        c.pump(0.1)
        if c.mode and all(v == 3 for v in c.mode.values()):
            write_state(state_path, "off")
            print("==> 锁屏 + 关屏（第 %d 次尝试）" % (attempt + 1), flush=True)
            return True
        print("关屏后又被唤醒，重试 (%d/4)" % (attempt + 1), flush=True)
    print("!! 连续 4 次未能保持关屏，放弃（保持亮屏）", flush=True)
    set_mode_confirmed(c, 0)
    write_state(state_path, "on")
    return False


def _on_sigusr1(_signum, _frame):
    FLAGS["toggle"] = 1


def _on_sigusr2(_signum, _frame):
    FLAGS["on"] = 1


def daemon_pid():
    try:
        with open(PID_PATH) as fh:
            pid = int(fh.read().split()[0])
        os.kill(pid, 0)
        return pid
    except (OSError, ValueError, IndexError):
        return None


def signal_daemon(sig, name):
    pid = daemon_pid()
    if pid is None:
        print("守护进程未运行（%s 不存在或进程已退出）" % PID_PATH)
        return 1
    os.kill(pid, sig)
    print("已向守护进程 pid=%d 发送 %s" % (pid, name))
    return 0


def cmd_daemon():
    """常驻进程：持有 Wayland 连接（息屏才持续），监听电源键做 锁屏+关屏 / 开屏。

    设计要点（全部经真机实测）：
      * KWin 在客户端断开时会把 DPMS 复原成 On ⇒ 必须常驻持有连接，断开即安全网。
      * 电源键在 /dev/input/event2 (mtk-spmi-keys)，报 KEY_POWER(116)；没有 /dev/uinput 可注入。
      * 关屏条件：loginctl lock-sessions（锁屏）+ DPMS Off；开屏：DPMS On。
      * 若外部（如 SSH loginctl unlock-session）解锁，轮询 LockedHint 自动开屏，避免留黑屏。
    """
    inputs = {}
    for path in INPUT_DEVICES:
        try:
            inputs[os.open(path, os.O_RDONLY | os.O_NONBLOCK)] = path
        except OSError as exc:
            print("打开 %s 失败: %s" % (path, exc), flush=True)
    if not inputs:
        print("没有任何可监听的输入设备，退出", flush=True)
        return 1
    print("监听输入设备: %s" % ", ".join(sorted(inputs.values())), flush=True)
    signal.signal(signal.SIGUSR1, _on_sigusr1)
    signal.signal(signal.SIGUSR2, _on_sigusr2)
    try:
        with open(PID_PATH, "w") as fh:
            fh.write("%d\n" % os.getpid())
    except OSError as exc:
        print("写 pid 文件失败: %s" % exc, flush=True)

    state_path = os.environ.get("K50_DPMS_STATE", "/run/k50-dpms.state")
    c = None
    off = False
    prev_off = False
    off_since = 0.0
    last_toggle = 0.0
    last_lock_check = 0.0

    while True:
        if c is None:
            try:
                c = Conn(SOCK_PATH)
                c.setup_dpms()
                c.set_mode(0)                      # 启动/重连时确保亮屏
                c.flush(timeout=0.5)
                off = False
                write_state(state_path, "on")
                print("已连接 %s，DPMS 就绪: %s" % (
                    SOCK_PATH, ", ".join("%s=%s" % (k, c.supported.get(k)) for k in c.outputs)), flush=True)
            except (OSError, EOFError, SystemExit) as exc:
                print("连接 Wayland 失败(%s)，3 秒后重试" % exc, flush=True)
                c = None
                time.sleep(3)
                continue

        try:
            ready, _, _ = select.select([c.s] + list(inputs.keys()), [], [], 1.0)
        except (OSError, ValueError):
            c = None
            continue

        for fd in ready:
            if fd == c.s:
                before = len(c.log)
                try:
                    c.pump(0.01)
                except (OSError, EOFError) as exc:
                    print("Wayland 连接断开(%s)，重连" % exc, flush=True)
                    c = None
                    break
                for line in c.log[before:]:
                    if line.startswith("dpms["):
                        print("   " + line, flush=True)
                if off and c.mode and any(v == 0 for v in c.mode.values()):
                    print("KWin 自行恢复 On -> 视为唤醒", flush=True)
                    off = False
                    write_state(state_path, "on")
                continue

            try:
                data = os.read(fd, 24 * 64)
            except OSError:
                continue
            if not data:                           # EOF：设备消失，别再空转
                print("输入设备 %s 已断开，停止监听" % inputs.get(fd), flush=True)
                try:
                    os.close(fd)
                except OSError:
                    pass
                inputs.pop(fd, None)
                continue
            for i in range(0, len(data) - 23, 24):
                _sec, _usec, typ, code, val = struct.unpack_from("qqHHi", data, i)
                if typ != 1 or val != 1:           # 只看 EV_KEY 的按下
                    continue
                now = time.time()
                print("按键 %s (code=%d) <- %s" % (KEYNAME.get(code, "?"), code, inputs[fd]), flush=True)
                if now - last_toggle < 0.8:
                    continue
                last_toggle = now
                if code == 116:                    # KEY_POWER
                    off = do_toggle(c, off, state_path)
                elif off:                          # 其它按键也唤醒
                    c.set_mode(0); c.flush(timeout=0.4); off = False
                    write_state(state_path, "on")
                    print("==> 唤醒（开屏，其它按键）", flush=True)

        if c is None:
            continue
        if FLAGS["toggle"]:
            FLAGS["toggle"] = 0
            off = do_toggle(c, off, state_path)
        if FLAGS["on"]:
            FLAGS["on"] = 0
            if off:
                c.set_mode(0); c.flush(timeout=0.4); off = False
                write_state(state_path, "on")
                print("==> 强制开屏（SIGUSR2）", flush=True)

        # 关屏后 8 秒内不查锁状态（loginctl lock-sessions 是异步的，LockedHint 会短暂还是 no）
        if off and not prev_off:
            off_since = time.time()
        prev_off = off
        if off and time.time() - off_since > 8.0 and time.time() - last_lock_check > 3.0:
            last_lock_check = time.time()
            locked = session_locked()
            if locked is not True:
                print("会话已解锁/不存在(locked=%s) -> 自动开屏" % locked, flush=True)
                c.set_mode(0); c.flush(timeout=0.4); off = False
                prev_off = False
                write_state(state_path, "on")
    return 0


def main(argv):
    if len(argv) < 2 or argv[1] not in ("probe", "off", "on", "cycle", "hold", "off-exit", "daemon",
                                        "toggle", "sig-on"):
        print(__doc__)
        return 2
    cmd = argv[1]
    if cmd == "daemon":
        return cmd_daemon()
    if cmd == "toggle":
        return signal_daemon(signal.SIGUSR1, "SIGUSR1（切换屏幕：亮→锁屏+关屏 / 灭→开屏）")
    if cmd == "sig-on":
        return signal_daemon(signal.SIGUSR2, "SIGUSR2（强制开屏）")
    secs = float(argv[2]) if len(argv) > 2 else (3.0 if cmd == "off" else 4.0)

    c = Conn(SOCK_PATH)
    show_rails("调用前")
    c.setup_dpms()
    print("---- 全局/事件 ----")
    for line in c.log:
        print("   " + line)
    print("---- 输出列表 ----")
    for label in c.outputs:
        print("   %s supported=%s mode=%s" % (label, c.supported.get(label),
                                              MODE_NAME.get(c.mode.get(label, -1), "?")))
    if cmd == "probe":
        return 0
    if cmd == "off-exit":
        print("==> 发送 DPMS Off 后立即退出（测试客户端断开后状态是否保持）")
        c.set_mode(3)
        c.flush(timeout=1.0)
        return 0

    try:
        if cmd in ("off", "cycle"):
            print("==> 发送 DPMS Off")
            c.set_mode(3)
            c.flush(timeout=1.0)
            time.sleep(0.7)
            show_rails("Off 后")
            time.sleep(max(0.0, secs - 0.7))
        if cmd == "hold":
            print("==> 保持连接 %s 秒（现在去按电源键/触屏，观察 mode 事件）" % secs)
            c.set_mode(0)
            end = time.time() + secs
            while time.time() < end:
                c.pump(0.3)
            print("---- 期间事件 ----")
            for line in c.log[-15:]:
                print("   " + line)
            return 0
    finally:
        print("==> 恢复 DPMS On")
        c.set_mode(0)
        try:
            c.flush(timeout=1.0)
            time.sleep(0.5)
            show_rails("On 后")
        except Exception as exc:                                # noqa: BLE001
            print("   恢复时异常: %s" % exc)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
