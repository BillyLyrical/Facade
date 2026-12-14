import sys
import os
import socket

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "..", "bindings", "python"))
from facade import Bind

passed = 0
failed = 0
skipped = 0


def check(name, cond, detail=""):
    global passed, failed
    if cond:
        passed += 1
        print(f"  PASS  {name}")
    else:
        failed += 1
        print(f"  FAIL  {name}  {detail}")


def skip(name, reason=""):
    global skipped
    skipped += 1
    detail = f"  ({reason})" if reason else ""
    print(f"  SKIP  {name}{detail}")


def facaded_running(path):
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    try:
        s.connect(path)
        s.close()
        return True
    except (ConnectionRefusedError, FileNotFoundError, PermissionError):
        return False


def main():
    facade_home = os.environ.get("FACADE_HOME", os.path.expanduser("~/dev/Facade/tmp/.facade"))
    bind_sock = os.path.join(facade_home, "sock", "facaded.sock")
    uri = f"unix://{bind_sock}"

    print("TestConnectFail...")
    try:
        Bind("unix:///nonexistent.sock")
        check("returns error on bad uri", False, "no exception raised")
    except Exception:
        check("returns error on bad uri", True)

    print("TestConnectFacaded...")
    if not facaded_running(bind_sock):
        skip("connected to facaded", "facaded not running")
        print(f"\n{passed} passed, {failed} failed, {skipped} skipped")
        return 0

    try:
        b = Bind(uri)
        check("connected to facaded", True)
    except Exception as e:
        check("connected to facaded", False, str(e))
        print(f"\n{passed} passed, {failed} failed, {skipped} skipped")
        return 1

    print("TestFd...")
    check("fd is int", isinstance(b.fd, int))
    check("fd >= 0", b.fd >= 0)

    print("TestHello...")
    try:
        b.hello("py-test")
        check("hello sent", True)
    except Exception as e:
        check("hello sent", False, str(e))

    print("TestRegister...")
    bp = (
        'Window[ title("test") Box[ orientation("vertical")'
        ' Label[ text("hello") Var[ bind("label_text") ] ]'
        ' Button[ text("click me") onclick("clicked") ]'
        ' Entry[ placeholder("type here") onchange("typed") send_mode("enter") ]'
        ' ] ]'
    )
    try:
        b.register(bp)
        check("register sent", True)
    except Exception as e:
        check("register sent", False, str(e))

    sigs = []
    vars_ = []
    got_surface = [False]

    def on_click(surface_id, name, val):
        sigs.append(("signal", surface_id, name, val))
        print(f"  >> signal s{surface_id}: {name} = {val}")

    def on_var(surface_id, name, val):
        vars_.append((surface_id, name, val))
        print(f"  >> var s{surface_id}: {name} = {val}")

    def on_var_all(surface_id, name, val):
        print(f"  >> var_all s{surface_id}: {name} = {val}")

    def on_face_crash():
        sigs.append(("crash", None, None))
        print("  >> face crashed")

    def on_disconnect():
        sigs.append(("disconnect", None, None))
        print("  >> disconnected")

    b.on_signal("clicked", on_click)
    b.on_signal("typed", on_click)
    b.on_var("typed", on_var)
    b.on_var_all(on_var_all)
    b.on_face_crashed(on_face_crash)
    b.on_disconnected(on_disconnect)
    check("handlers registered", True)

    print("Waiting for face (OK_SURFACE)...")
    for i in range(50):
        try:
            b.poll(200)
        except RuntimeError as e:
            print(f"  >> poll error: {e}")
        if b.surface_id != 0:
            got_surface[0] = True
            break
    check("OK_SURFACE received", got_surface[0])

    if got_surface[0]:
        print("Sending var to face...")
        try:
            b.send_var_string("label_text", "from python")
            check("send_var_string", True)
        except Exception as e:
            check("send_var_string", False, str(e))

        print("Listening... click the button, type in the entry, then wait 15s")
        try:
            for _ in range(75):
                b.poll(200)
        except KeyboardInterrupt:
            pass
        except RuntimeError:
            pass

    print("Disconnecting...")
    b.disconnect()
    check("disconnected", True)

    if sigs:
        check("received signals", True, str(sigs))
    else:
        check("received signals", False, "no signals received")

    print(f"\n{passed} passed, {failed} failed, {skipped} skipped")
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
