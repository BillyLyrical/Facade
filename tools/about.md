# Facade Tools

Helper scripts for building, running, and deploying Facade.

All scripts respect `$FACADE_HOME` (defaults to `~/.facade`) and `$REPO` (defaults to `~/dev/Facade`).

read  `facade/doc/install.md`

## Scripts

### setup.sh — first-time environment setup (batch truth)

Creates the `$FACADE_HOME` directory structure, default config, pre-initializes the
SQLite DB (avoids glibc malloc corruption on fresh databases), seeds `font_types`
and faces from `~/bin`, installs NNG + facade libs to `$FACADE_HOME/lib/`, and
installs the systemd user service.

```bash
tools/setup.sh                    # set up ~/.facade
FACADE_HOME=/other/path tools/setup.sh  # custom home
```

Safe to re-run — skips existing config and DB. **No display, no facaded, no
wizard required.** Every other path assumes this (or an equivalent home) exists.

#### First-run split: setup.sh · facade-wiz · groucho

| Layer | When | What |
|-------|------|------|
| **`tools/setup.sh`** | Always (batch) | Dirs, create-if-missing config, empty DB, font/face seeds, libs, systemd unit |
| **`facade-wiz`** (`apps/facade-wiz/`) | Optional, new users | Interactive defaults under **squiz** (no facaded): default face, font_size, style pick, i18n import → writes the same config/DB, then exits |
| **groucho** / **fonzie** | After facaded is up | Ongoing admin (faces, prefs, styles via `CMD_SET_STYLE`, fonts tab) |

```bash
# Typical new-user path
tools/setup.sh          # batch bootstrap (or let facade-wiz run it)
tools/update.sh         # build + install binaries including facade-wiz
# optional interactive pass (needs an installed face, e.g. veneer):
squiz -f "$HOME/bin/veneer" \
      -b "$HOME/.facade/apps/facade-wiz/facade-wiz.face" \
      -l "$HOME/bin/facade-wiz"
systemctl --user enable --now facaded
```

squiz hosts the wizard UI only (in-process broker, temp sockets). Writes go to
**real `$FACADE_HOME`** via the same file/sqlite patterns as `setup.sh` — not a
second setup stack. Ongoing changes belong in groucho, not the wizard.

### facade-wiz — optional interactive first-run (under squiz)

App under `apps/facade-wiz/`. Runs **without facaded/systemd/`[prefs] admin`**.
Ensures `setup.sh` has run, then collects:

- default face (rescan `~/bin` · same seed list as setup)
- font size (`[face] font_size`)
- optional style under `$FACADE_HOME/styles/facade-kv/` (bind later in groucho)
- optional `tools/i18n.sh import-all`

**Finish** writes config + face rows and exits. Does not enable systemd, does
not configure QUIC peers, does not replace groucho. Details:
`apps/facade-wiz/plan.md`.

### update.sh — rebuild and restart everything

The main daily driver. Stops all running facade processes (systemctl + pkill),
rebuilds every binary from source, installs libs to `$FACADE_HOME/lib/` and
binaries to `~/bin/`, cleans stale logs, and restarts facaded.

```bash
tools/update.sh       # full rebuild + restart
```

Build order: com → bind → face → facaded → squiz → polyglot → veneer → rapture → groucho.

Optional app deps (not in core build order): `libjansson-dev` for `apps/facade-acme`.

### clean.sh — remove build artifacts and logs

Removes `.o` files, built binaries in source tree, and all log files
(`$FACADE_HOME/log/*.log`, `test/tmp/veneer-*.log`, `~/dev/tmp/veneer-*.log`).

```bash
tools/clean.sh        # clean everything
```

### logs.sh — view or clear log files

```bash
tools/logs.sh              # show last 20 lines of all logs
tools/logs.sh facaded      # tail -f facaded log
tools/logs.sh groucho      # tail -f groucho log
tools/logs.sh veneer       # tail -f latest veneer log
tools/logs.sh --clear      # delete all log files
```

Log locations:
- `$FACADE_HOME/log/facaded.log` — broker daemon
- `$FACADE_HOME/log/groucho.log` — admin app
- `~/dev/tmp/veneer-*.log` — GTK3 face (per-session)
- `~/dev/tmp/rapture-*.log` — Clay/Raylib face (per-session)

### i18n.sh — manage translations via polyglot

Wrapper around the polyglot CLI for i18n file management.

```bash
tools/i18n.sh index              # generate 00INDEX from [about] sections
tools/i18n.sh list               # list available translations
tools/i18n.sh import-all         # import all 68 bundled translations into DB
tools/i18n.sh import en.i18n     # import a single file
tools/i18n.sh import i18n/       # import a directory
tools/i18n.sh zip                # create facade-i18n.i18nz archive
tools/i18n.sh zip ~/out.i18nz   # custom output path
```

### test.sh — run test suites

```bash
tools/test.sh           # run all tests
tools/test.sh parse     # parser tests
tools/test.sh i18n      # i18n tests
tools/test.sh python    # python bindings
tools/test.sh go        # go bindings
```

### test_harness.sh — dev test environment

Sets up a self-contained FACADE_HOME at `test/tmp/.facade` for development
testing. Starts facaded + groucho with isolated config, DB, and sockets.

```bash
tools/test_harness.sh              # setup + start facaded + groucho
tools/test_harness.sh setup        # setup only
tools/test_harness.sh start        # setup + start
tools/test_harness.sh stop         # stop all
tools/test_harness.sh log          # tail facaded log
tools/test_harness.sh status       # check processes
tools/test_harness.sh env          # print env vars for sourcing
```

### facade-identity — compute app identity

C CLI sharing `facade/src/identity_hash.h` with the broker (single source of
truth). Output: `name=hash[0:8]` (basename + SHA-256 of resolved path, 8 hex).
Most users never run this — facade manages `~/.facade/apps/{identity}/` on
install. Call it from the tree or install optionally:

```bash
make -C tools                         # build ./tools/facade-identity
./tools/facade-identity ~/bin/groucho # → groucho=4f8bc8c4
make -C tools install                 # optional: copy to ~/bin/
```

Replaces the old `tools/identity.sh` (FNV-1a / 5 hex / Python).

### migrate_dirs.sh — migrate blueprints to identity-based layout

One-time migration from the old `~/.facade/blueprints/{app}/` layout to the
new `~/.facade/apps/{name}=manual/blueprints/` structure. Uses `name=manual`
as identity since the exe path hash can't be computed retroactively.

```bash
tools/migrate_dirs.sh    # migrate old blueprints to new layout
```

After migration, re-pin blueprints via groucho to get proper identities.

### deploy.sh — deploy to a remote machine

Copies binaries, libs, and tools to a remote host via rsync/ssh. Stops
remote services first, syncs, runs setup, restarts facaded. Preserves
remote config, DB, i18n, and blueprints.

```bash
tools/deploy.sh user@host          # deploy binaries + libs only
tools/deploy.sh user@host --dev    # also sync repo for remote builds
```

Requires: ssh key access, gcc/make/sqlite3 on remote.

**Peer demo after deploy:** configure `[transport]` + `[peers]` on both
hosts — one-pager `facade/doc/demo_peer.md`. Planned wrapper
`tools/demo_remote.sh` (not yet written) would run
`test/quic/test_net.sh` with `PEER=… N4_REMOTE=1`.

## Common Workflows

**Daily development:**
```bash
tools/update.sh        # rebuild + restart, see your changes
tools/logs.sh facaded  # watch facaded log
```

**Testing i18n changes:**
```bash
tools/clean.sh && tools/update.sh
tools/i18n.sh import-all
tools/logs.sh groucho  # test in groucho UI
```

**Fresh machine setup:**
```bash
tools/setup.sh         # create dirs + config + DB (batch; always safe)
tools/update.sh        # build + install everything
# optional GUI first-run (see facade-wiz under setup.sh), then:
systemctl --user enable --now facaded
```

**Deploy to another machine:**
```bash
tools/update.sh                    # build locally first
tools/deploy.sh user@other-host    # ship it
```

## Directory Layout

```
~/.facade/                 # FACADE_HOME — all runtime state
  config                  # INI config (preserved across updates)
  db/facade.db            # SQLite database (preserved)
  lib/                    # shared libs — refreshed by update.sh
  log/                    # log files — cleaned by update.sh
  sock/                   # IPC sockets (created at runtime)
  styles/                 # GTK3/CSS stylesheets for faces
    facade-kv/            # generic key=value stylesheets
    gtk3/                 # GTK CSS stylesheets
  apps/                   # per-app directories
    groucho/              # admin app (ongoing)
      admin-v0.1.face   # blueprint files (by extension)
    facade-wiz/           # optional first-run wizard blueprint
      facade-wiz.face
    fonzie/               # font selector app
      fonzie.face
  i18n/                   # personal translation overrides (preserved)

~/bin/
  facaded         # broker daemon
  squiz           # single-app dev runtime
  polyglot        # i18n CLI tool
  groucho         # admin app
  veneer          # GTK3 face
  rapture         # Clay/Raylib face
```

**update.sh** refreshes: `~/bin/*`, `~/.facade/lib/*`
**update.sh** preserves: config, DB, blueprints, i18n, logs (until --clear)
**setup.sh** creates: dirs, config, DB, systemd service — never overwrites existing
