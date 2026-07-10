import sys
import os

sys.path.insert(0, os.path.dirname(os.path.dirname(__file__)))
from _masque_bind import Bind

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
    masque_home = os.environ.get("MASQUE_HOME")
    if not masque_home:
        print("MASQUE_HOME not set — not running under squiz")
        sys.exit(1)

    face_sock = os.path.join(masque_home, "face.sock")
    check("face.sock exists", os.path.exists(face_sock), face_sock)

    uri = f"unix://{face_sock}"
    print(f"  connecting to {uri}")
    b = Bind(uri)
    check("connected", b is not None)
    check("fd valid", isinstance(b.fd, int) and b.fd >= 0)

    b.hello("py-logic")
    check("hello sent", True)

    bp = 'App[]\n  Window[ title("test") ]\n    Box[ orientation("vertical") ]\n      Label[ text("hello") ]\n      Button[ text("click me") signal("clicked") ]\n'
    b.register(bp)
    check("register sent", True)

    sigs = []
    vars_ = []

    def on_click(name, val):
        sigs.append((name, val))

    def on_var_all(name, val):
        vars_.append((name, val))

    def on_face_crash():
        sigs.append(("crash", None))

    def on_disconnect():
        sigs.append(("disconnect", None))

    b.on_signal("clicked", on_click)
    b.on_var_all(on_var_all)
    b.on_face_crashed(on_face_crash)
    b.on_disconnected(on_disconnect)

    for _ in range(50):
        b.poll(100)

    b.send_signal_string("clicked", "from-python")
    check("send_signal_string", True)

    b.send_var_string("test_key", "test_val")
    check("send_var_string", True)

    for _ in range(20):
        b.poll(100)

    check("events received", len(sigs) > 0 or len(vars_) > 0,
          f"sigs={sigs} vars={vars_}")

    b.disconnect()
    check("disconnect", True)

    print(f"\n{passed} passed, {failed} failed")
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
