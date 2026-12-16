#!/usr/bin/env python3
"""Pair / trust / connect a BlueZ device by address, then report state.

Usage: bt_pair.py DF:0A:03:B1:45:82
Requires bt_agent.py already running (it provides the default agent).
"""
import sys
import dbus

ADAPTER = "/org/bluez/hci0"
TIMEOUT = 45  # seconds, per blocking call


def dev_path(addr):
    return ADAPTER + "/dev_" + addr.upper().replace(":", "_")


def props(path):
    return dbus.Interface(
        dbus.SystemBus().get_object("org.bluez", path),
        "org.freedesktop.DBus.Properties",
    )


def show(addr):
    p = props(dev_path(addr))
    for key in ("Name", "Address", "Paired", "Bonded", "Trusted", "Connected",
                "ServicesResolved", "WakeAllowed", "Icon"):
        try:
            print("  %-18s %s" % (key, p.Get("org.bluez.Device1", key)))
        except dbus.DBusException:
            print("  %-18s <n/a>" % key)


def main():
    addr = sys.argv[1]
    bus = dbus.SystemBus()
    bus.set_exit_on_disconnect(False)
    path = dev_path(addr)

    dev = dbus.Interface(bus.get_object("org.bluez", path), "org.bluez.Device1")
    p = props(path)

    print("== before ==")
    show(addr)

    try:
        print("== Pair() ==")
        dev.Pair(timeout=TIMEOUT)
        print("   Pair returned OK")
    except dbus.DBusException as exc:
        print("   Pair failed: %s" % exc.get_dbus_name())

    # Trust must be set even if pairing only half-succeeded: it lets the kernel
    # accept the device's reconnections without asking again.
    try:
        p.Set("org.bluez.Device1", "Trusted", dbus.Boolean(True))
        print("== Trusted=True ==")
    except dbus.DBusException as exc:
        print("   trust failed: %s" % exc.get_dbus_name())

    try:
        print("== Connect() ==")
        dev.Connect(timeout=TIMEOUT)
        print("   Connect returned OK")
    except dbus.DBusException as exc:
        print("   Connect failed: %s" % exc.get_dbus_name())

    print("== after ==")
    show(addr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
