#!/usr/bin/env python3
"""fp_enroll_client.py -- 桌面/命令行 enroll 客户端，走他们自己的 net.reactivated.Fprint。

用法（设备上 root 跑）：
    fp_enroll_client.py probe          # 只验证管道：claim -> EnrollStart -> 8s -> EnrollStop
    fp_enroll_client.py enroll [secs]  # 真录：实时打印 EnrollStatus，直到 completed/failed/超时
    fp_enroll_client.py list           # 列已录手指
    fp_enroll_client.py verify [secs]  # 验证一次（也要按压）
环境变量：
    FP_USER    默认 k50
    FP_FINGER  默认 right-index
"""
import os
import sys
import time

import dbus
from dbus.mainloop.glib import DBusGMainLoop
from gi.repository import GLib

SERVICE = "net.reactivated.Fprint"
MGR = "/net/reactivated/Fprint/Manager"
DEV = "/net/reactivated/Fprint/Device/0"
MGR_IFACE = "net.reactivated.Fprint.Manager"
DEV_IFACE = "net.reactivated.Fprint.Device"

USER = os.environ.get("FP_USER", "k50")
FINGER = os.environ.get("FP_FINGER", "right-index-finger")


def connect():
    DBusGMainLoop(set_as_default=True)
    bus = dbus.SystemBus()
    dev = dbus.Interface(bus.get_object(SERVICE, DEV), DEV_IFACE)
    mgr = dbus.Interface(bus.get_object(SERVICE, MGR), MGR_IFACE)
    return bus, mgr, dev


def main(argv):
    mode = argv[1] if len(argv) > 1 else "probe"
    bus, mgr, dev = connect()

    try:
        print("devices:", [str(x) for x in mgr.GetDevices()])
    except Exception as e:  # noqa: BLE001
        print("GetDevices failed:", e)
        return 2

    if mode == "list":
        try:
            print("enrolled:", [str(x) for x in dev.ListEnrolledFingers(USER)])
        except dbus.exceptions.DBusException as e:
            print("enrolled: [] (%s)" % e.get_dbus_name())
        return 0

    def on_enroll(result, done):
        print(f"[enroll] {result} done={bool(done)}", flush=True)
        if done:
            loop.quit()

    def on_complete(finger):
        print(f"[enroll] EnrollComplete({finger})", flush=True)

    bus.add_signal_receiver(on_enroll, signal_name="EnrollStatus",
                            dbus_interface=DEV_IFACE)
    bus.add_signal_receiver(on_complete, signal_name="EnrollComplete",
                            dbus_interface=DEV_IFACE)

    print("claim as", USER)
    dev.Claim(USER)

    loop = GLib.MainLoop()
    rc = 0
    try:
        if mode == "probe":
            print("EnrollStart(", FINGER, ") -- not pressing, just watching plumbing", flush=True)
            dev.EnrollStart(FINGER)
            GLib.timeout_add_seconds(8, lambda: (loop.quit(), False)[1])
            loop.run()
            print("EnrollStop")
            dev.EnrollStop()
            print("PROBE OK: pipeline reached the press gate")
            return 0

        budget = float(argv[2]) if len(argv) > 2 else 120.0
        print(f"EnrollStart({FINGER}) -- press the sensor once per prompt ({budget:.0f}s budget)", flush=True)
        t0 = time.time()

        def deadline():
            print(f"[enroll] budget {budget:.0f}s reached", flush=True)
            loop.quit()
            return False

        GLib.timeout_add_seconds(int(budget), deadline)
        if mode == "enroll":
            dev.EnrollStart(FINGER)
        elif mode == "verify":
            dev.VerifyStart(FINGER)
        else:
            print("unknown mode", mode)
            return 2
        loop.run()
        try:
            dev.EnrollStop() if mode == "enroll" else dev.VerifyStop()
        except Exception:  # noqa: BLE001
            pass
        print(f"elapsed {time.time() - t0:.1f}s")
    finally:
        try:
            dev.Release()
        except Exception:  # noqa: BLE001
            pass
    return rc


if __name__ == "__main__":
    sys.exit(main(sys.argv))
