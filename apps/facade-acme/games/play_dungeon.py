#!/usr/bin/env python3
"""drive facade-acme: Acme Dungeon — react to door signals, set vars."""
import json
import random
import subprocess
import sys
import time

ACME = "/home/clam/bin/facade-acme"
BP = "/home/clam/dev/Facade/Facade/apps/facade-acme/games/dungeon.face"

def send(proc, obj):
    line = json.dumps(obj, separators=(",", ":"))
    proc.stdin.write(line + "\n")
    proc.stdin.flush()
    r = proc.stdout.readline()
    if not r:
        raise RuntimeError("acme closed stdout")
    return json.loads(r)

def main():
    rounds = int(sys.argv[1]) if len(sys.argv) > 1 else 3
    proc = subprocess.Popen(
        [ACME, "--name", "acme-dungeon"],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        bufsize=1,
    )
    try:
        ready = json.loads(proc.stdout.readline())
        print("ready:", ready)

        r = send(proc, {"cmd": "load", "path": BP})
        print("load:", r)
        if not r.get("ok"):
            return 1

        r = send(proc, {"cmd": "wait", "ms": 8000, "until": "surface"})
        print("wait:", r)
        if r.get("surfaces", 0) < 1:
            print("no surface", file=sys.stderr)
            return 1

        score = 0
        plays = 0
        treasure = random.randint(1, 3)

        # initial state
        send(proc, {"cmd": "set", "var": "score", "value": str(score)})
        send(proc, {"cmd": "set", "var": "plays", "value": str(plays)})
        send(proc, {"cmd": "set", "var": "msg",
                    "value": "Pick door 1, 2, or 3…"})

        for i in range(rounds):
            # drain events for a bit
            send(proc, {"cmd": "wait", "ms": 2500})
            r = send(proc, {"cmd": "signals", "clear": True})
            events = r.get("events", [])
            doors = [e for e in events
                     if e.get("type") == "signal"
                     and e.get("name", "").startswith("door")]
            resets = [e for e in events
                      if e.get("type") == "signal" and e.get("name") == "reset"]

            if resets and not doors:
                treasure = random.randint(1, 3)
                send(proc, {"cmd": "set", "var": "title", "value": "Choose a door"})
                send(proc, {"cmd": "set", "var": "msg",
                            "value": "New round — pick a door…"})
                print(f"round {i}: reset")
                continue

            if not doors:
                # auto-pick for demo so the game progresses without a human
                pick = random.randint(1, 3)
                print(f"round {i}: no click, auto-pick {pick}")
                # synthesize by asking user? for headless demo, set result only
                # can't inject click into face — only human can click.
                # So: if no signal, show prompt and continue waiting once more.
                send(proc, {"cmd": "set", "var": "msg",
                            "value": "Waiting for a door click…"})
                send(proc, {"cmd": "wait", "ms": 4000})
                r = send(proc, {"cmd": "signals", "clear": True})
                doors = [e for e in r.get("events", [])
                         if e.get("type") == "signal"
                         and e.get("name", "").startswith("door")]
                if not doors:
                    print(f"round {i}: still no click — human must play")
                    continue

            name = doors[-1]["name"]  # last click wins
            pick = int(name.replace("door", ""))
            plays += 1
            if pick == treasure:
                score += 1
                msg = f"Door {pick} had the TREASURE! +1"
                title = "You win!"
            else:
                msg = f"Door {pick} was empty… treasure was door {treasure}."
                title = "Try again"
            treasure = random.randint(1, 3)  # shuffle next

            send(proc, {"cmd": "set", "var": "score", "value": str(score)})
            send(proc, {"cmd": "set", "var": "plays", "value": str(plays)})
            send(proc, {"cmd": "set", "var": "title", "value": title})
            send(proc, {"cmd": "set", "var": "msg", "value": msg})
            print(f"round {i}: pick={pick} score={score}/{plays} — {msg}")

        st = send(proc, {"cmd": "state"})
        print("final state:", json.dumps(st, indent=2))
        send(proc, {"cmd": "quit"})
        return 0
    finally:
        try:
            proc.stdin.close()
        except Exception:
            pass
        try:
            proc.wait(timeout=3)
        except Exception:
            proc.kill()

if __name__ == "__main__":
    sys.exit(main())
