# How to run a Facade app with facaded

`facaded` is up under systemd (`~/.facade/sock/facaded.sock`, default face `veneer`).
**You launch the app yourself** — the broker never starts apps:

```bash
~/bin/hello          # or groucho, countdown, visage, …
```

What happens inside (`apps/hello/main.c:86-151`):

1. App dials `unix://$FACADE_HOME/sock/facaded.sock`
   (override: `--facaded-socket` / `$FACADE_BROKER_URI`).
2. `HELLO` → facaded derives identity from `/proc/{pid}/exe`
   (`name=sha256(path)[0:8]`).
3. App `REGISTER`s blueprint text (default `~/.facade/apps/hello/hello.face`,
   or `--blueprint`).
4. **facaded spawns the face** (faces registry / `[face] default`), which
   draws the window.
5. `OK_SURFACE` carries the face's app-channel URI; the app dials that
   socket and thereafter talks **directly** to the face (vars app→face,
   signals face→app). facaded is out of that path.

Prereqs: facaded running, face registered in the DB `faces` table, DISPLAY
for the face process, blueprint file (or DB pin) for the app.

---

## Socket home policy (P1–P6)

All Facade UDS live under `$FACADE_HOME/sock/` — never `/tmp`.
Full policy: `facade/doc/install.md` → *Socket home policy*.

| Socket | Path |
|---|---|
| BIND | `$FACADE_HOME/sock/facaded.sock` |
| FACE | `$FACADE_HOME/sock/face.sock` |
| App channel | `$FACADE_HOME/sock/<stem>-<session>-<nonce>.sock` |
| squiz pair | `$FACADE_HOME/sock/squiz-XXXXXX-{bind,face}.sock` |

- Faces pass a **stem** to `facade_face_hello(f, "veneer")`; the face lib
  composes the URI. Full URIs (`unix://…`, `peer://…`) are used as-is.
- **Tidy-up (facaded owns it):** app-channel socks are removed when the face
  dies — `kill_deadline` force-kill, `FACE_DISCONNECT`, and a startup sweep
  of `stem-sid-nonce.sock`. Face `atexit`/destroy unlink is optional
  belt-and-suspenders only; do not rely on 3rd-party faces to clean up.
- Overrides: `FACADE_HOME`/`--home` (root), `[broker] listen`/`face_listen`/
  `--bind` (broker pair), squiz `-d` (squiz only). Faces get no path flag.
- `sock/` is mode `0700`.

---

## Remote: app on one host, window on another

One broker per host. **Remote = broker↔broker only** (QUIC + PSK); apps
and faces never cross the network — each side still talks to its own
facaded over local UDS.

**Host A** (face/window side — listens), `~/.facade/config`:

```ini
[transport]
quic_listen = quic://<A_IP>:4433
quic_cert   = /home/<user>/.facade/certs/cert.pem
quic_key    = /home/<user>/.facade/certs/key.pem
quic_psk    = <SHARED_PSK>          ; required for non-loopback

[peers]
share = *                            ; or a comma list, e.g. hello
```

Certs: `FACADE_HOME=/tmp/facade-certs tools/quic_certs.sh`, then copy
`cert.pem` / `key.pem` to `~/.facade/certs/` on **both** hosts.

**Host B** (app side — dials):

```ini
[transport]
quic_psk    = <SHARED_PSK>          ; must match A

[peers]
peer  = quic://<A_IP>:4433
share = hello                        ; only this app crosses; empty = nothing
```

Start **A** first, then **B**; run `hello` on B — the window renders on
A’s display. Verify with `facade-ctl sessions` (peer surfaces show
`peer://`) or `share→peer` lines in B’s `facaded.log`.

Two-host walkthrough (copy/clone tiers, agent setup, troubleshooting):
`apps/demonstrator/ai-setup-network-demo.md`. Wire/config reference:
`facade/doc/demo_peer.md`. Design and open questions: `facade/doc/network.md`.

---

## Failure modes

| Symptom | Cause | Check |
|---|---|---|
| **Window opens, no text, buttons dead** | Broker→face tree path is fine (window exists), but **app↔face channel never connected**. Labels are `Var`-bound → empty without the app; `onclick` signals go nowhere. | app log: `nng_dial to … failed` |
| Dial refused, sock file missing while `/proc/net/unix` shows a path | **Mount-namespace split** (sandbox/`PrivateTmp` `/tmp`). Fixed for default paths by P1 (home dir is shared); a full URI override into `/tmp` can still do this. | `grep /tmp /proc/$(pgrep -x facaded)/mountinfo` vs `/proc/self/mountinfo` — different `device` field |
| Stale `.sock` under `sock/` after a crash | Face died hard (SIGKILL / no destroy) | **facaded** unlinks on kill + `FACE_DISCONNECT` + startup sweep. Look for `SOCK_UNLINK:` in `facaded.log` |
| Same failure after X-close / Quit | App never linked, so `SURFACE_CLOSE` handshake stalls | `facaded.log`: `CLOSE_TIMEOUT: surface 1 state=4 too long` |
| Buttons dead *with* text | Face/link up, but app didn't register the signal handler or process is wedged | app's own log |
| "Address already in use" / two brokers | Stray `facaded` (demonstrator sandboxes, or facaderade + systemd both) | `pgrep -a -x facaded` — want exactly one |
| Face vanishes immediately | No `DISPLAY` in facaded's environment (systemd `PassEnvironment`) | `tools/logs.sh veneer` |
| `facaderade start` while systemd owns facaded | Facaderade only checks its pid file → spawns a second broker | Don't mix; this box is systemd-owned |

**User shell vs sandboxed agent:** with P1 the app-channel is under
`$FACADE_HOME` (usually the shared home), so both can dial it. Keep
listen URIs off `/tmp`.

---

## How to run squiz (no facaded)

**squiz** is a single-app broker: one blueprint, one face, one logic.
No DB, no config, no facaded. Use it to poke Facade before committing
to a session.

sqyuz also can **lint** blueprints.

**Use absolute paths** — `posix_spawn` will not resolve relative ones:

```bash
cd ~/dev/Facade/Facade
export LD_LIBRARY_PATH="$PWD/facade/lib:${LD_LIBRARY_PATH}"

./facade/src/squiz/squiz \
  -f "$PWD/faces/veneer/veneer" \
  -b "$PWD/apps/hello/hello.face" \
  -l "$PWD/apps/hello/hello" \
  -- --blueprint "$PWD/apps/hello/hello.face"
```

| Flag | Meaning |
|------|---------|
| `-f` | face binary (veneer, flintlock, …) |
| `-b` | blueprint squiz parses and sends to the face |
| `-l` | logic binary (hello) |
| `-d` | socket dir or template (`DIR` or `PATH-XXXXXX.sock`); default `$FACADE_HOME/sock/` |
| `-s` | stylesheet to hot-reload (squiz/demonstrator) |
| `-- …` | argv for the logic binary — pass `--blueprint` so it registers the same tree |

What should happen:

1. squiz spawns the face and sends the widget tree
2. squiz spawns hello; hello connects via `FACADE_BROKER_URI` (set by squiz)
3. A **Hello Facade** window appears
4. **Greet** updates the label; **Quit** (or closing the window) tears everything down

Logs: `$FACADE_HOME/log/hello.log` and squiz stderr.

**Preview only** (window, no logic):

```bash
./facade/src/squiz/squiz \
  -f "$PWD/faces/veneer/veneer" \
  -b "$PWD/apps/hello/hello.face" \
  -t 5000
```

Sockets follow the same policy (P1): default pair is
`$FACADE_HOME/sock/squiz-XXXXXX-{bind,face}.sock`. `-d` is the P6 escape
hatch for tests (explicit override). Full flags:
`facade/doc/squiz.md`, walkthrough: `LETS_GET_STARTED.md` §1.
