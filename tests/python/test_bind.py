import sys
import os
import time

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "..", "bindings", "python"))
from masque import Bind

passed = 0
failed = 0


def check(name, cond, detail=""):
    global passed, failed
    if cond:
        passed += 1
        print(f"  PASS  {name}")
    else:
        failed += 1
        print(f"  FAIL  {name}  {detail}")


def main():
    masque_home = os.environ.get("MASQUE_HOME", os.path.expanduser("~/dev/Masque/tmp/.masque"))
    bind_sock = os.path.join(masque_home, "sock", "broker.sock")
    uri = f"unix://{bind_sock}"

    print(f"TestConnectFail...")
    try:
        Bind("unix:///nonexistent.sock")
        check("returns error on bad uri", False, "no exception raised")
    except Exception:
        check("returns error on bad uri", True)

    print(f"TestConnectMasqued...")
    try:
        b = Bind(uri)
        check("connected to masqued", True)
    except Exception as e:
        check("connected to masqued", False, str(e))
        print(f"\n{passed} passed, {failed} failed")
        return 1

    print(f"TestFd...")
    check("fd is int", isinstance(b.fd, int))
    check("fd >= 0", b.fd >= 0)

    print(f"TestHello...")
    try:
        b.hello("py-test")
        check("hello sent", True)
    except Exception as e:
        check("hello sent", False, str(e))

    print(f"TestRegister...")
    bp = 'Window[ title("test") Box[ orientation("vertical") Label[ text("hello") ] Button[ text("click me") onclick("clicked") ] ] ]'
    try:
        b.register(bp)
        check("register sent", True)
    except Exception as e:
        check("register sent", False, str(e))

    print(f"TestCallbacks...")
    sigs = []
    vars_ = []

    def on_click(name, val):
        sigs.append(("signal", name, val))

    def on_var_all(name, val):
        vars_.append(("var", name, val))

    def on_face_crash():
        sigs.append(("crash", None, None))

    def on_disconnect():
        sigs.append(("disconnect", None, None))

    def on_ack(ok, msg):
        sigs.append(("ack", ok, msg))

    def on_state(msg_type, payload):
        sigs.append(("state", msg_type, payload))

    b.on_signal("clicked", on_click)
    b.on_var_all(on_var_all)
    b.on_face_crashed(on_face_crash)
    b.on_disconnected(on_disconnect)
    b.on_ack(on_ack)
    b.on_state(on_state)
    check("handlers registered", True)

    print(f"TestPoll...")
    for _ in range(5):
        b.poll(100)
    check("poll ok", True)

    print(f"TestDisconnect...")
    b.disconnect()
    check("disconnected", True)

    print(f"\n{passed} passed, {failed} failed")
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
