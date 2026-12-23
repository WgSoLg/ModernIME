"""Check a real installed DEB in a disposable Fcitx/D-Bus session, never the desktop."""
from contextlib import contextmanager
from pathlib import Path
import argparse
import platform
import subprocess
import tempfile
import time

from gi.repository import Gio, GLib

SERVICE = "org.fcitx.Fcitx5"
DBUS = "org.freedesktop.DBus"
CONTEXT = "org.fcitx.Fcitx.InputContext1"


@contextmanager
def process(argv, **kwargs):
    child = subprocess.Popen(argv, **kwargs)
    try:
        yield child
    finally:
        if child.poll() is None:
            child.terminate()
            try:
                child.wait(timeout=5)
            except subprocess.TimeoutExpired:
                child.kill()
                child.wait()


def exercise(home, cold_ms):
    env = {"HOME": str(home), "PATH": "/usr/local/bin:/usr/bin:/bin", "LANG": "C.UTF-8",
           "XDG_CONFIG_HOME": str(home / "config"), "XDG_DATA_HOME": str(home / "data"),
           "XDG_CACHE_HOME": str(home / "cache"), "XDG_RUNTIME_DIR": str(home / "runtime"),
           "XDG_SESSION_TYPE": "x11"}
    (home / "runtime").mkdir(mode=0o700)
    for name in ("fcitx5", "modernime"):
        (home / "config" / name).mkdir(parents=True)
    (home / "config/fcitx5/profile").write_text(
        "[Groups/0]\nName=Default\nDefault Layout=us\nDefaultIM=modernime\n"
        "[Groups/0/Items/0]\nName=keyboard-us\n[Groups/0/Items/1]\nName=modernime\n"
        "[GroupOrder]\n0=Default\n", encoding="utf-8")
    (home / "config/modernime/settings.conf").write_text(
        "learning.enabled=false\nlearning.context_enabled=false\n", encoding="utf-8")
    with process(["dbus-daemon", "--session", "--nofork", "--print-address=1"],
                 env=env, stdout=subprocess.PIPE, text=True) as daemon:
        address = daemon.stdout.readline().strip()
        assert address and daemon.poll() is None, "private D-Bus did not start"
        env["DBUS_SESSION_BUS_ADDRESS"] = address
        bus = Gio.DBusConnection.new_for_address_sync(
            address, Gio.DBusConnectionFlags.AUTHENTICATION_CLIENT |
            Gio.DBusConnectionFlags.MESSAGE_BUS_CONNECTION, None, None)

        def call(dest, path, iface, method, sig=None, args=(), timeout_ms=5000):
            params = GLib.Variant(sig, args) if sig else None
            return bus.call_sync(dest, path, iface, method, params, None,
                                 Gio.DBusCallFlags.NONE, timeout_ms, None).unpack()

        with process(["fcitx5", "-D", "-k", "-u", "testui", "--disable",
                      "xcb,xim,wayland,waylandim,ibusfrontend"], env=env) as fcitx:
            deadline = time.monotonic() + 20
            while not call(DBUS, "/org/freedesktop/DBus", DBUS, "NameHasOwner", "(s)", (SERVICE,))[0]:
                assert fcitx.poll() is None and time.monotonic() < deadline, "Fcitx did not start"
                time.sleep(0.1)
            pid, = call(DBUS, "/org/freedesktop/DBus", DBUS,
                        "GetConnectionUnixProcessID", "(s)", (SERVICE,))
            assert pid == fcitx.pid, "D-Bus service is not the isolated child"
            started = time.monotonic()
            path, _ = call(SERVICE, "/org/freedesktop/portal/inputmethod",
                           "org.fcitx.Fcitx.InputMethod1", "CreateInputContext", "(a(ss))",
                           ([("program", "modernime-package-smoke"), ("display", "")],), cold_ms)
            print(f"CreateInputContext: {time.monotonic() - started:.3f}s", flush=True)
            commits = []
            bus.signal_subscribe(SERVICE, CONTEXT, "CommitString", path, None,
                                 Gio.DBusSignalFlags.NONE,
                                 lambda *args: commits.append(args[5].unpack()[0]))
            call(SERVICE, path, CONTEXT, "SetCapability", "(t)", (2 | 16,))
            call(SERVICE, path, CONTEXT, "FocusIn", timeout_ms=cold_ms)
            controller = "org.fcitx.Fcitx.Controller1"
            call(SERVICE, "/controller", controller, "SetCurrentIM", "(s)", ("modernime",), cold_ms)
            assert call(SERVICE, "/controller", controller, "CurrentInputMethod") == ("modernime",)
            cold_seconds = time.monotonic() - started
            print(f"Cold engine ready: {cold_seconds:.3f}s (limit {cold_ms / 1000:g}s)", flush=True)
            assert cold_seconds <= cold_ms / 1000, "cold engine initialization exceeded its limit"
            for key in "nihao1":
                for release in (False, True):
                    consumed, = call(SERVICE, path, CONTEXT, "ProcessKeyEvent", "(uuubu)",
                                     (ord(key), 0, 0, release, int(time.monotonic()*1000) % 2**32))
                    if not release:
                        assert consumed, f"key {key} was not accepted"
            deadline = time.monotonic() + 3
            while not commits and time.monotonic() < deadline:
                GLib.MainContext.default().iteration(False)
                time.sleep(0.01)
            assert commits == ["你好"], f"unexpected CommitString: {commits!r}"
            loaded = {line.split()[-1] for line in Path(f"/proc/{pid}/maps").read_text().splitlines()
                      if line.endswith("/modernime_fcitx5.so")}
            packaged = {line for line in subprocess.check_output(
                ["dpkg-query", "-L", "modernime"], text=True, env=env).splitlines()
                if line.endswith("/modernime_fcitx5.so")}
            assert len(loaded) == 1 and loaded == packaged, (loaded, packaged)
            call(SERVICE, path, CONTEXT, "DestroyIC")
            print("PASS installed package:", next(iter(loaded)), "nihao1 → 你好")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--emulated-arm-cold-start", action="store_true",
                        help="allow 30s for cold initialization under ARM user-mode emulation only")
    args = parser.parse_args()
    if args.emulated_arm_cold_start and platform.machine() != "aarch64":
        parser.error("the emulated-ARM cold-start allowance requires an AArch64 process")
    with tempfile.TemporaryDirectory(prefix="modernime-package-smoke-") as directory:
        exercise(Path(directory), 30000 if args.emulated_arm_cold_start else 5000)
