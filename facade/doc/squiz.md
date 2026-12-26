# squiz

> Status: **current** (as of 2026-12-20)
> Audience: developers iterating on blueprints/faces; operators running a one-shot window
> Related: [ai_intro.md](ai_intro.md) (squiz in the tour), [writing_facades.md](writing_facades.md) (preview tool), [facade_acme.md](facade_acme.md) (look loop + CSS), [network.md](network.md) (what squiz is *not*)
> Build: `make -C facade/src/squiz` → `facade/src/squiz/squiz`

**squiz** is a one-shot facade runtime: a policy shell over `libfacade-broker`.
No config file, no DB, no daemon. One face, one blueprint, one logic binary
(or a built-in preview). It exists for fast local iteration and for demos
that must not depend on `facaded`.

```
squiz -f /abs/path/faces/veneer/veneer \
      -b /abs/path/apps/hello/hello.face \
      -l /abs/path/apps/hello/hello
```

> **Paths must be absolute.** The face and logic are launched with
> `posix_spawn`, which does no PATH lookup and does not resolve against the
> caller's cwd — a relative `-f`/`-b`/`-l` fails to spawn. Use `$PWD/…`,
> `$(realpath …)`, or an anchored `$REPO/…` variable.

---

## Flags

| Flag | Meaning |
|------|---------|
| `-f <path>` | face binary (spawned; **absolute path** — posix_spawn) |
| `-b <path>` | blueprint squiz parses and sends to the face (**absolute path**) |
| `-l <path>` | logic binary (**absolute path**). Without it, squiz runs a **preview** app in-process and exits after a short timeout |
| `-- …` | argv for the logic binary (`--` separates it from squiz flags) |
| `-s <path>` | stylesheet. `.face-kv` or `.css` (dialect from the extension); mtime hot-reload via SIGHUP watch |
| `-i <lang>` | i18n language, loaded from `~/.facade/i18n/<lang>.i18n` |
| `-t <ms>` | timeout. Without `-l`, preview lifetime (default 5000). With `-l`, a hard deadline |
| `-d <path>` | socket dir or template — see [Socket paths](#socket-paths) |
| `-r` | report: note that logs went to stderr |
| `-v` | verbose (log output is stderr anyway) |
| `--lint` | parse / validate / lint only. No broker, no window |
| `--stats` | blueprint density stats (works alone with `-b`, or with `--lint`) |
| `--show-stylesheets` | list `~/.facade/faces/<face>/styles/` and exit |

`-f` and `-b` are required except for `--lint` / `--stats` (which need only
`-b`) and the list/help modes.

---

## Linter

`squiz --lint` is the fast feedback path. It never starts a broker and never
opens a window — read the file, parse, validate, lint, print, exit.

```sh
squiz --lint -b apps/hello/hello.face
squiz --lint --stats -b apps/groucho/groucho.face          # + density report
squiz --stats -b apps/hello/hello.face                    # stats only
```

Three output kinds, all on stderr:

| Line | Stage | Exit |
|------|-------|------|
| `PARSE ERROR <line>:<col>: <msg>` | syntax | 1 |
| `VALIDATE ERROR <line>:<col>: <msg>` | type / property legality | 1 |
| `WARN <line>:<col>: <msg>` (or `WARN: <msg>`) | lint style | **1** under `--lint`, ignored at runtime |

`--stats` adds two informational lines (never affect exit):

```
stats: widgets=N props=N windows=N depth=N
busiest: <Widget> <line>:<col> children=N
```

Dense blueprints are fine — there is no many-children lint rule. Stats is
how you see which container is carrying the load.

`--lint` exits **1 if any WARN remains** — lint output is treated as a
failure so it can gate a hook or a test. The runtime path prints the same
WARNs but continues.

Lint does not need `-f`: a face cannot turn a blueprint illegal. That is the
shape you want in a pre-commit check:

```sh
for b in apps/*/*.face faces/*/*.face; do
  facade/src/squiz/squiz --lint -b "$b" || echo "FAIL $b"
done
```

---

## Socket paths

Every runtime session exposes two Unix sockets:

| Socket | Who dials it | Protocol |
|--------|--------------|----------|
| `…-face.sock` | the face (veneer) | FACE channel |
| `…-bind.sock` | the app / facade-ctl / facade-acme | BIND channel |

Same wire `facaded` speaks. Resolution order:

1. **`-d ARG`** — highest priority. Two forms:
   - `-d DIR` — directory (created if missing). Pair lands inside as
     `DIR/squiz-<id>-{face,bind}.sock`
   - `-d PATH-XXXXXX.sock` — template. The `XXXXXX` run is expanded to
     random `[a-z0-9]`, then `-face` / `-bind` are derived:
     `PATH-<id>-face.sock`, `PATH-<id>-bind.sock`
2. **`$FACADE_HOME/sock/`** (default home `~/.facade`) — but only if that
   home directory exists. Same flat layout facaded uses
   (`sock/facaded.sock`, `sock/face.sock`).
3. **`$TMPDIR`**
4. **`/tmp/`**

On every run squiz logs the resolved names — these are the return values for
wrappers; never make a caller scrape a hidden tmpdir:

```
face-uri: unix:///home/you/.facade/sock/squiz-ku1bm3-face.sock
bind-uri: unix:///home/you/.facade/sock/squiz-ku1bm3-bind.sock
```

On exit (and on post-start errors) both socket files are unlinked. Shared
directories are never removed.

### Why not one fixed path?

Two live squizs must coexist (the demonstrator runs narrator + countdown side
by side), and a predictable UDS name in `/tmp` is a squatting target. The
random `<id>` is a stem, not a `mkdtemp` directory: `sock/` stays flat like
facaded's, and `mkstemp`/`mkdtemp` cannot be used because they insist `XXXXXX`
sit at the very end of the template — our names carry `-face`/`-bind` and
`.sock`.

---

## Remote control over ssh -L

squiz is **local-only by design** — it never dials `quic://`, never reads
config, never peers. But its BIND socket is ordinary Facade wire, and
OpenSSH can forward a Unix socket to a Unix socket (OpenSSH 6.7+):

```sh
# host A (has the display): run squiz, pin the socket names
squiz -f /abs/path/faces/veneer/veneer \
      -b /abs/path/apps/hello/hello.face \
      -d /tmp/squiz-demo.sock \
      -l /bin/sleep -- 3600 &

# host B: forward the bind socket only
ssh -N -L /tmp/remote-bind.sock:/tmp/squiz-demo-bind.sock you@host-a &

# host B: talk Facade wire to a window on A
FACADE_BROKER_URI=unix:///tmp/remote-bind.sock facade-ctl sessions
```

Notes that matter:

- **Tunnel `…-bind.sock` only.** The face dials `…-face.sock` on its own
  host — it needs a display, so it stays next to squiz. You are controlling
  a remote window, not relocating one. Letters here match StageC /
  `demo_peer.md`: **A = face/display**, **B = app/remote client**.
- **`-d` is for this.** Pinning the name means the `ssh -L` line is known
  before squiz starts. If you prefer random names, scrape `bind-uri:` from
  squiz's stderr and substitute it.
- **Identity degrades to sshd.** The remote accept comes from sshd, so
  `SO_PEERCRED` is sshd's pid and `bp_compute_identity` falls back to
  `name=00000000`. Harmless under squiz — every squiz op ignores
  `app_identity` — and **fatal** under facaded, where identity keys DB
  blueprint resolution and policy. This trick is **squiz-only**. Do not
  point it at a real facaded.
- **Hold the session.** Without `-l`, squiz is a ~5s preview one-shot. Use
  `-l /bin/sleep -- 3600` (or any long-lived logic) when a remote client
  needs the window to stay up.
- See [network.md](network.md) for the supported multi-host topology
  (broker ↔ broker over `quic://` / `ssh -L`). A face or app never dials a
  foreign host.

---

## Runtime behavior

| Piece | Behavior |
|-------|----------|
| Preview (no `-l`) | in-process bind app registers `main`; lifetime `-t` or 5000 ms |
| Logic exit | ends the session (squiz tears down face + broker) |
| SIGHUP | reload blueprint / style / i18n — `Name register → resolve_blueprint` re-reads the `-b` file |
| SIGINT / SIGTERM | clean shutdown, unlink sockets |
| i18n | file-based `~/.facade/i18n/<lang>.i18n` — no DB. `acme set` updates its own cache; ctl → app is what feeds acme |
| Style | `-s file.css` → `op_resolve_stylesheet` (dialect from extension) → bundled on NEW_SURFACE |
| Spawn | `posix_spawn`, absolute paths required |
| Children | inherit `LD_LIBRARY_PATH=$FACADE_HOME/lib:…` so they find `libfacade-*` + `libnng` |

squiz is **not** a substitute for facaded: no sessions DB, no crash restore,
no TAKE/REPLACE, no multi-app fan-out, no `[prefs] admin`, no peers. When you
outgrow it, `tools/update.sh` starts facaded and the same apps connect over
`$FACADE_HOME/sock/facaded.sock`.

---

## See also

- [LETS_GET_STARTED.md](../../LETS_GET_STARTED.md) — first window under squiz
- [facade_acme.md](facade_acme.md#look-loop-acme-squiz-css-no-admin) — look loop: acme + squiz + CSS
- `facade/src/squiz/plan.md` — design notes (socket layout, what stays in the .so)
- `test/squiz/` — CLI tests (`make -C test/squiz test`)
