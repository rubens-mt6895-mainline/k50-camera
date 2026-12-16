#!/usr/bin/env python3
"""Clean pair sequence for a BLE HID device: disconnect -> remove -> rediscover -> pair.

Usage: bt_pair2.py DF:0A:03:B1:45:82
Requires bt_agent.py running (auto-accept default agent).
"""
import sys
import time
import dbus

ADAPTER = "/org/bluez/hci0"
TIMEOUT = 60


def bus():
    return dbus.SystemBus()


def path_for(addr):
    return ADAPTER + "/dev_" + addr.upper().replace(":", "_")


def call(fn, *args, **kw):
    try:
        return fn(*args, **kw), None
    except dbus.DBusException as exc:
        return None, exc.get_dbus_name()


def dump(addr):
    p = dbus.Interface(bus().get_object("org.bluez", path_for(addr)),
                       "org.freedesktop.DBus.Properties")
    out = []
    for key in ("Name", "Paired", "Bonded", "Trusted", "Connected",
                "ServicesResolved", "WakeAllowed"):
        try:
            out.append("%s=%s" % (key, p.Get("org.bluez.Device1", key)))
        except dbus.DBusException:
            out.append("%s=<n/a>" % key)
    print("   " + "  ".join(out))


def main():
    addr = sys.argv[1]
    path = path_for(addr)
    b = bus()
    adapter = dbus.Interface(b.get_object("org.bluez", ADAPTER), "org.bluez.Adapter1")

    print("== 1. 断开 + 移除旧记录 ==")
    try:
        dev = dbus.Interface(b.get_object("org.bluez", path), "org.bluez.Device1")
        _, err = call(dev.Disconnect)
        print("   Disconnect: %s" % (err or "ok"))
    except dbus.DBusException:
        print("   设备对象不存在（跳过 Disconnect）")
    _, err = call(adapter.RemoveDevice, path)
    print("   RemoveDevice: %s" % (err or "ok"))

    print("== 2. 重新发现（LE，12 秒）==")
    _, err = call(adapter.SetDiscoveryFilter,
                  dbus.Dictionary({"Transport": dbus.String("le"),
                                   "DuplicateData": dbus.Boolean(True)},
                                  signature="sv"))
    print("   SetDiscoveryFilter: %s" % (err or "ok"))
    _, err = call(adapter.StartDiscovery)
    print("   StartDiscovery: %s" % (err or "ok"))
    time.sleep(12)
    _, err = call(adapter.StopDiscovery)
    print("   StopDiscovery: %s" % (err or "ok"))
    time.sleep(1)

    try:
        dev = dbus.Interface(b.get_object("org.bluez", path), "org.bluez.Device1")
    except dbus.DBusException as exc:
        print("!! 重新发现后设备对象仍不存在：%s" % exc.get_dbus_name())
        return 1

    print("== 3. 配对前状态 ==")
    dump(addr)

    print("== 4. Pair() ==")
    t0 = time.time()
    _, err = call(dev.Pair, timeout=TIMEOUT)
    print("   Pair: %s (%.1fs)" % (err or "ok", time.time() - t0))
    dump(addr)

    print("== 5. Trusted + Connect ==")
    props = dbus.Interface(b.get_object("org.bluez", path),
                           "org.freedesktop.DBus.Properties")
    _, err = call(props.Set, "org.bluez.Device1", "Trusted", dbus.Boolean(True))
    print("   Trust: %s" % (err or "ok"))
    _, err = call(dev.Connect, timeout=TIMEOUT)
    print("   Connect: %s" % (err or "ok"))
    time.sleep(4)
    dump(addr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
