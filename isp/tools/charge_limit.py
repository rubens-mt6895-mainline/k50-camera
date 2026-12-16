#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""K50 (rubens/mt6895) 电池充电限制器 —— 冲到 STOP% 停止，低于 RESUME% 继续充。

机制（mt6375-chg / power_supply "mtk-master-charger"，2026-10-11 实测）：
  * 停止充电 = 写 constant_charge_voltage = STOP_CV_MV（低于当前电池电压，
    充电器输出电流立刻变 0；此时机器由电池供电，电池缓慢放电）
  * 允许充电 = 写 constant_charge_voltage = CHARGE_CV_MV（DT 默认 4450 mV）
  实测：CV=4450 -> ichg≈0.76 A 正常充电；CV=3900 -> ichg=0，bat.status=Discharging；
        写回 4450 -> 立刻恢复充电。
  注意：charge_term_current 被驱动钳到 800 且不生效；input_current_limit=0 被钳到
        100 也能停充，但语义不如 CV 干净，故只用 CV。

用法：
  charge_limit.py daemon     常驻（systemd 用）
  charge_limit.py status     打印一次状态
  charge_limit.py stop       立即停充（写 STOP_CV_MV）
  charge_limit.py charge     立即恢复充电（写 CHARGE_CV_MV）
配置：/etc/k50-charge-limit.conf（KEY=VALUE），环境变量 K50_CL_* 可覆盖。
"""
import os
import signal
import sys
import time

BAT = os.environ.get("K50_CL_BAT", "/sys/class/power_supply/bq28z610-0")
CHG = os.environ.get("K50_CL_CHG", "/sys/class/power_supply/mtk-master-charger")
CONF = os.environ.get("K50_CL_CONF", "/etc/k50-charge-limit.conf")

DEFAULTS = {
    "STOP": "80",           # 达到该电量(%)即停止充电
    "RESUME": "60",         # 降到该电量(%)以下恢复充电
    "STOP_CV_MV": "3900",   # 停充时写入的恒压值（必须低于电池实际电压）
    "CHARGE_CV_MV": "4450", # 正常充电时的恒压值
    "POLL_SECONDS": "20",          # 充电中的轮询间隔
    "STOPPED_POLL_SECONDS": "5",   # 已停充时的轮询间隔（用于自愈复检）
    "STATE_FILE": "/var/lib/k50-charge-limit.state",
}


def log(msg):
    print("[cl] %s" % msg, flush=True)


def load_conf():
    cfg = dict(DEFAULTS)
    try:
        with open(CONF, "r") as fh:
            for line in fh:
                line = line.strip()
                if not line or line.startswith("#") or "=" not in line:
                    continue
                k, v = line.split("=", 1)
                cfg[k.strip()] = v.strip()
    except OSError:
        pass
    for k in list(cfg):
        env = os.environ.get("K50_CL_" + k)
        if env:
            cfg[k] = env
    return cfg


def read(path, default=None):
    try:
        with open(path, "r") as fh:
            return fh.read().strip()
    except OSError:
        return default


def read_int(path, default=None):
    v = read(path)
    try:
        return int(v)
    except (TypeError, ValueError):
        return default


def write(path, value):
    """写 sysfs；返回 (ok, 读回值)。失败不抛异常，由调用方决定怎么处理。"""
    try:
        with open(path, "w") as fh:
            fh.write(str(value))
    except OSError as exc:
        return False, "write-error:%s" % exc
    time.sleep(0.3)
    return True, read(path, "?")


def set_cv(mv):
    ok, back = write(CHG + "/constant_charge_voltage", mv)
    return ok and str(back) == str(mv), back


def snapshot():
    return {
        "cap": read_int(BAT + "/capacity"),
        "bat_status": read(BAT + "/status", "?"),
        "online": read_int(CHG + "/online"),
        "cv": read_int(CHG + "/constant_charge_voltage"),
        "ichg": read(CHG + "/current_now"),
        "ibat": read(BAT + "/current_now"),
    }


def fmt(snap):
    return ("cap=%s%% bat=%s onAC=%s cv=%s ichg=%s ibat=%s"
            % (snap["cap"], snap["bat_status"], snap["online"],
               snap["cv"], snap["ichg"], snap["ibat"]))


class Limiter(object):
    def __init__(self, cfg):
        self.cfg = cfg
        self.stop = int(cfg["STOP"])
        self.resume = int(cfg["RESUME"])
        self.stop_cv = int(cfg["STOP_CV_MV"])
        self.charge_cv = int(cfg["CHARGE_CV_MV"])
        self.state_file = cfg["STATE_FILE"]
        self.stopped = read(self.state_file) == "1"
        self.keep_running = True

    # ---- state ----
    def save(self):
        try:
            tmp = self.state_file + ".tmp"
            with open(tmp, "w") as fh:
                fh.write("1" if self.stopped else "0")
            os.replace(tmp, self.state_file)
        except OSError as exc:
            log("warning: cannot write state file: %s" % exc)

    # ---- actions ----
    def do_stop(self, why):
        ok, back = set_cv(self.stop_cv)
        log("STOP charging (%s) -> cv=%s (readback %s%s)"
            % (why, self.stop_cv, back, "" if ok else " !!WRITE-FAILED"))
        return ok

    def do_charge(self, why):
        ok, back = set_cv(self.charge_cv)
        log("ALLOW charging (%s) -> cv=%s (readback %s%s)"
            % (why, self.charge_cv, back, "" if ok else " !!WRITE-FAILED"))
        return ok

    # ---- one policy pass ----
    def step(self, verbose=False):
        snap = snapshot()
        cap = snap["cap"]
        if cap is None:
            log("warning: battery capacity unreadable; %s" % fmt(snap))
            return
        # 低于恢复线：无论插不插电都解除 stopped（拔电时只是记账，不写寄存器）
        if cap <= self.resume and self.stopped:
            self.stopped = False
        if snap["online"] == 1:
            if not self.stopped and cap >= self.stop:
                self.do_stop("cap %d%% >= %d%%" % (cap, self.stop))
                self.stopped = True
            elif self.stopped and cap <= self.resume:
                self.do_charge("cap %d%% <= %d%%" % (cap, self.resume))
                self.stopped = False
            elif self.stopped:
                # 自愈：驱动/充电器重新初始化会改写 CV，或充电又悄悄开始
                ibat = read_int(BAT + "/current_now", 0) or 0
                if snap["cv"] != self.stop_cv or ibat > 50000:
                    self.do_stop("re-apply (cv=%s ibat=%sua status=%s)"
                                 % (snap["cv"], ibat, snap["bat_status"]))
        self.save()
        if verbose:
            log("%s state=%s" % (fmt(snap),
                                 "stopped" if self.stopped else "charging"))
        return snap

    def daemon(self):
        self.step(verbose=True)
        n = 0
        while self.keep_running:
            if self.stopped:
                wait = max(3, int(self.cfg["STOPPED_POLL_SECONDS"]))
            else:
                wait = max(5, int(self.cfg["POLL_SECONDS"]))
            time.sleep(wait)
            if not self.keep_running:
                break
            n += 1
            self.step(verbose=(n % 15 == 0))
        self.do_charge("daemon exiting")


def main():
    cfg = load_conf()
    lim = Limiter(cfg)
    cmd = sys.argv[1] if len(sys.argv) > 1 else "daemon"

    if cmd == "daemon":
        def on_term(signum, frame):
            lim.keep_running = False
        signal.signal(signal.SIGTERM, on_term)
        signal.signal(signal.SIGINT, on_term)
        log("start: stop>=%d%% resume<=%d%% stop_cv=%dmV charge_cv=%dmV poll=%s/%ss "
            "state=%s" % (lim.stop, lim.resume, lim.stop_cv, lim.charge_cv,
                          cfg["POLL_SECONDS"], cfg["STOPPED_POLL_SECONDS"],
                          "stopped" if lim.stopped else "charging"))
        lim.daemon()
    elif cmd == "status":
        snap = lim.step(verbose=True)
        if snap is None:
            return 1
    elif cmd == "stop":
        lim.do_stop("manual"); lim.stopped = True; lim.save()
    elif cmd == "charge":
        lim.do_charge("manual"); lim.stopped = False; lim.save()
    else:
        print(__doc__)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
