#!/usr/bin/env python3
"""Discover LE devices, then pair+trust+connect the first one whose name matches.

Usage: bt_find_pair.py [name-substring]     (default: Logitech)
"""
import sys
import time
import dbus

ADAPTER = "/org/bluez/hci0"
TIMEOUT = 60


class ObjectManager(object):
    def __init__(self, b):
        self.om = dbus.Interface(
            b.get_object("org.bluez", "/"), "org.freedesktop.DBus.ObjectManager")

    def devices(self):
        out = {}
        for path, ifaces in self.om.GetManagedObjects().items():
            dev = ifaces.get("org.bluez.Device1")
            if dev:
                out[path] = dict(dev)
        return out


def main():
    needle = sys.argv[1] if len(sys.argv) > 1 else "logitech"
    b = dbus.SystemBus()
    adapter = dbus.Interface(b.get_object("org.bluez", ADAPTER), "org.bluez.Adapter1")

    print("== LE 扫描 20 秒 ==")
    try:
        adapter.SetDiscoveryFilter(dbus.Dictionary(
            {"Transport": dbus.String("le"), "DuplicateData": dbus.Boolean(True)},
            signature="sv"))
        adapter.StartDiscovery()
    except dbus.DBusException as exc:
        print("   启动扫描失败: %s" % exc.get_dbus_name())
        return 1
    time.sleep(20)
    try:
        adapter.StopDiscovery()
    except dbus.DBusException:
        pass

    om = ObjectManager(b)
    devs = om.devices()
    print("== 发现 %d 个设备 ==" % len(devs))
    target = None
    for path, props in sorted(devs.items()):
        name = props.get("Name") or props.get("Alias") or ""
        addr = props.get("Address")
        print("   %-20s %-28s rssi=%s" % (str(addr), name, props.get("RSSI", "-")))
        low = (name + " " + str(props.get("Alias", ""))).lower()
        if needle.lower() in low and target is None:
            target = (path, addr, name)

    if target is None:
        print("!! 没找到名字含 %r 的设备" % needle)
        return 2

    path, addr, name = target
    print("== 目标: %s %s ==" % (addr, name))
    dev = dbus.Interface(b.get_object("org.bluez", path), "org.bluez.Device1")
    props = dbus.Interface(b.get_object("org.bluez", path),
                           "org.freedesktop.DBus.Properties")

    t0 = time.time()
    try:
        dev.Pair(timeout=TIMEOUT)
        print("   Pair: ok (%.1fs)" % (time.time() - t0))
    except dbus.DBusException as exc:
        print("   Pair: %s (%.1fs)" % (exc.get_dbus_name(), time.time() - t0))

    try:
        props.Set("org.bluez.Device1", "Trusted", dbus.Boolean(True))
        print("   Trusted: ok")
    except dbus.DBusException as exc:
        print("   Trusted: %s" % exc.get_dbus_name())

    t0 = time.time()
    try:
        dev.Connect(timeout=TIMEOUT)
        print("   Connect: ok (%.1fs)" % (time.time() - t0))
    except dbus.DBusException as exc:
        print("   Connect: %s (%.1fs)" % (exc.get_dbus_name(), time.time() - t0))

    time.sleep(4)
    for key in ("Name", "Address", "Paired", "Bonded", "Trusted",
                "Connected", "ServicesResolved", "WakeAllowed"):
        try:
            print("   %-18s %s" % (key, props.Get("org.bluez.Device1", key)))
        except dbus.DBusException:
            print("   %-18s <n/a>" % key)
    return 0


if __name__ == "__main__":
    sys.exit(main())
