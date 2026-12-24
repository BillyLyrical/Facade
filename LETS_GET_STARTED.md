# Let's Get Started

Run walkthrough: first **hello** window under **squiz**, then identity /
blueprints / i18n under `~/.facade`. When you want the whole story on
screen, the self-guided tour is [`apps/demonstrator/`](apps/demonstrator/)
(`run.sh` — you click Next; it never drives the apps).

**Install and build first — [INSTALL](INSTALL)** (packages, siblings, `make nng`,
`tools/setup.sh` / `tools/update.sh`). That file is the single source of truth
for getting a built tree. This document assumes you already have one.

Paths below assume you are in the Facade repo root:

```bash
cd ~/dev/Facade/Facade
```

---

## 1. Run hello in squiz

**squiz** is a single-app broker: no config, no DB — face + blueprint + logic only. You do **not** need facaded running.

Use **absolute paths** (`posix_spawn` will not resolve relative ones):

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
| `-f` | face binary (veneer) |
| `-b` | blueprint squiz parses and sends to the face |
| `-l` | logic binary (hello) |
| `-d` | socket dir or template (`DIR` or `PATH-XXXXXX.sock`); default `~/.facade/sock/` |
| `-- …` | argv for hello — pass `--blueprint` so it registers the same tree |

What should happen:

1. squiz spawns veneer and sends the widget tree  
2. squiz spawns hello; hello connects via `FACADE_BROKER_URI` (set by squiz)  
3. A **Hello Facade** window appears  
4. **Greet** updates the label; **Quit** (or closing the window) tears everything down  

Logs: `$FACADE_HOME/log/hello.log` (default `~/.facade/log/hello.log`) and squiz stderr.

Preview only (no logic — just the window):

```bash
./facade/src/squiz/squiz \
  -f "$PWD/faces/veneer/veneer" \
  -b "$PWD/apps/hello/hello.face" \
  -t 5000
```

---

## 2. App identity, blueprints, and i18n under `~/.facade`

### Hashed app identity (`name=hash`)

facaded does **not** trust the HELLO name alone. At HELLO it reads
`/proc/{pid}/exe` and builds:

```
identity = basename(exe) + "=" + sha256(resolved_exe_path)[0:4] as 8 hex
```

The hash lives in **`facade/src/identity_hash.h`** (normative — broker and CLI share it):

```bash
make -C tools
./tools/facade-identity ~/bin/groucho
# → groucho=4f8bc8c4    (example; hash depends on the absolute path)
```

Blueprints and per-app data live under that identity:

```
~/.facade/apps/groucho=4f8bc8c4/            # hashed dir (real files)
~/.facade/apps/groucho -> groucho=4f8bc8c4  # optional short symlink for humans
```

Same basename at a different install path ⇒ different hash ⇒ no clobber.
Reinstalling to a new path changes the identity (old dir is orphaned).

### Blueprint install

Apps should ship a `.face` next to the binary. On first run the broker can
import it into `~/.facade/apps/{identity}/` (see
[`facade/doc/todo/blueprint_install.md`](facade/doc/todo/blueprint_install.md)).
Until that lands, copy manually:

```bash
ID=$(./tools/facade-identity ~/bin/groucho)   # e.g. groucho=4f8bc8c4
mkdir -p "$HOME/.facade/apps/$ID"
cp apps/groucho/*.face "$HOME/.facade/apps/$ID/"
# optional readable alias:
ln -sfn "$ID" "$HOME/.facade/apps/groucho"
```

### i18n install

Two places under `~/.facade`:

| Path | Scope | Level |
|------|--------|-------|
| `~/.facade/i18n/my_very_own.i18n` | Global user overrides | 1 |
| `~/.facade/apps/{identity}/i18n/app.i18n` | App source strings (ships with app) | 0 |
| `~/.facade/apps/{identity}/i18n/my_very_own.i18n` | Per-app user overrides | 2 |

**Install (setup):**

```bash
mkdir -p ~/.facade/i18n
# app source (example — fonzie ships en.i18n in-tree):
ID=$(./tools/facade-identity ~/bin/fonzie)
mkdir -p "$HOME/.facade/apps/$ID/i18n"
cp apps/fonzie/en.i18n "$HOME/.facade/apps/$ID/i18n/app.i18n"
```

**Bundled language packs** (all apps / DB, not the personal dirs):

```bash
tools/i18n.sh import-all    # polyglot → ~/.facade/db/facade.db
```

Personal overrides are plain `.i18n` files you edit; they are preserved by
`tools/update.sh`. App `app.i18n` is re-imported on app register when present.

Design notes: [`facade/doc/todo/blueprint_install.md`](facade/doc/todo/blueprint_install.md),
[`facade/doc/translation.md`](facade/doc/translation.md).

### Face registry (renderers)

Faces (veneer, flintlock, dandy, …) are **not** under
`~/.facade/apps/`. They are registered by id → binary path in the SQLite
`faces` table so facaded can spawn them by name.

```bash
# what is registered:
sqlite3 ~/.facade/db/facade.db 'SELECT id, path, is_default FROM faces;'

# seed missing rows from ~/bin (also runs on first tools/setup.sh):
#   veneer flintlock dandy trinket pewter → INSERT OR IGNORE
tools/setup.sh
```

Admin tools list them with `facade_bind_cmd_query_faces` (`CMD_STATE_FACES`).
Add/remove: groucho Faces tab, or `facade_bind_cmd_add_face` /
`facade_bind_cmd_remove_face` (admin). Copying a binary into `~/bin` is not
enough — it must be in the registry.

Full write-up: [`facade/doc/install.md`](facade/doc/install.md) → **Face registry**.

---

## Next steps

| Goal | Where |
|------|--------|
| **See it all (self-guided tour)** | **[`apps/demonstrator/run.sh`](apps/demonstrator/)** · script [`apps/demonstrator/script.md`](apps/demonstrator/script.md) |
| **Two-host remote demo** (app on B, window on A) | [`apps/demonstrator/StageC.md`](apps/demonstrator/StageC.md) · one-pager [`facade/doc/demo_peer.md`](facade/doc/demo_peer.md) |
| Install / build / rebuild | **[INSTALL](INSTALL)** · daily driver `tools/update.sh` |
| Full broker + multi-app | `tools/update.sh`, then `hello` (no squiz) |
| First-run wizard (optional) | [INSTALL](INSTALL) §6 · [`apps/facade-wiz/plan.md`](apps/facade-wiz/plan.md) · split in [`tools/about.md`](tools/about.md) |
| How apps work | [`apps/plan.md`](apps/plan.md), [`apps/hello/plan.md`](apps/hello/plan.md) |
| Identity / blueprint / i18n install | section **2** above · [`facade/doc/todo/blueprint_install.md`](facade/doc/todo/blueprint_install.md) · `tools/facade-identity` |
| Face registry (add/remove/list renderers) | section **2** “Face registry” · [`facade/doc/install.md`](facade/doc/install.md) |
| Architecture / wire | [`facade/doc/ai_intro.md`](facade/doc/ai_intro.md) |
| Tools (logs, tests, i18n) | [`tools/about.md`](tools/about.md) |
| V4 lifecycle test regime | [`facade/src/broker/lifecycle/About.md`](facade/src/broker/lifecycle/About.md) · [`facade/doc/states.md`](facade/doc/states.md) |
| Unit tests | `tools/test.sh` · lifecycle: `make -C test/lifecycle test` |

Daily driver once facaded is in play: `tools/update.sh` then `tools/logs.sh facaded`.
