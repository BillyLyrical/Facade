# Masque Tools

Helper scripts for building, running, and deploying Masque.

All scripts respect `$MASQUE_HOME` (defaults to `~/.masque`) and `$REPO` (defaults to `~/dev/Masque`).

## Scripts

### setup.sh — first-time environment setup

Creates the `$MASQUE_HOME` directory structure, default config, pre-initializes the
SQLite DB (avoids glibc malloc corruption on fresh databases), installs NNG + masque
libs to `$MASQUE_HOME/lib/`, and installs the systemd user service.

```bash
tools/setup.sh                    # set up ~/.masque
MASQUE_HOME=/other/path tools/setup.sh  # custom home
```

Safe to re-run — skips existing config and DB.

### update.sh — rebuild and restart everything

The main daily driver. Stops all running masque processes (systemctl + pkill),
rebuilds every binary from source, installs libs to `$MASQUE_HOME/lib/` and
binaries to `~/bin/`, cleans stale logs, and restarts masqued.

```bash
tools/update.sh       # full rebuild + restart
```

Build order: com → bind → face → masqued → squiz → polyglot → veneer → rapture → groucho.

### clean.sh — remove build artifacts and logs

Removes `.o` files, built binaries in source tree, and all log files
(`$MASQUE_HOME/log/*.log`, `tests/tmp/veneer-*.log`, `~/dev/tmp/veneer-*.log`).

```bash
tools/clean.sh        # clean everything
```

### logs.sh — view or clear log files

```bash
tools/logs.sh              # show last 20 lines of all logs
tools/logs.sh masqued      # tail -f masqued log
tools/logs.sh groucho      # tail -f groucho log
tools/logs.sh veneer       # tail -f latest veneer log
tools/logs.sh --clear      # delete all log files
```

Log locations:
- `$MASQUE_HOME/log/masqued.log` — broker daemon
- `$MASQUE_HOME/log/groucho.log` — admin app
- `~/dev/tmp/veneer-*.log` — GTK3 facade (per-session)
- `~/dev/tmp/rapture-*.log` — Clay/Raylib facade (per-session)

### i18n.sh — manage translations via polyglot

Wrapper around the polyglot CLI for i18n file management.

```bash
tools/i18n.sh index              # generate 00INDEX from [about] sections
tools/i18n.sh list               # list available translations
tools/i18n.sh import-all         # import all 68 bundled translations into DB
tools/i18n.sh import en.i18n     # import a single file
tools/i18n.sh import i18n/       # import a directory
tools/i18n.sh zip                # create masque-i18n.i18nz archive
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

### deploy.sh — deploy to a remote machine

Copies binaries, libs, and tools to a remote host via rsync/ssh. Stops
remote services first, syncs, runs setup, restarts masqued. Preserves
remote config, DB, i18n, and blueprints.

```bash
tools/deploy.sh user@host          # deploy binaries + libs only
tools/deploy.sh user@host --dev    # also sync repo for remote builds
```

Requires: ssh key access, gcc/make/sqlite3 on remote.

## Common Workflows

**Daily development:**
```bash
tools/update.sh        # rebuild + restart, see your changes
tools/logs.sh masqued  # watch masqued log
```

**Testing i18n changes:**
```bash
tools/clean.sh && tools/update.sh
tools/i18n.sh import-all
tools/logs.sh groucho  # test in groucho UI
```

**Fresh machine setup:**
```bash
tools/setup.sh         # create dirs + config + DB
tools/update.sh        # build + install everything
```

**Deploy to another machine:**
```bash
tools/update.sh                    # build locally first
tools/deploy.sh user@other-host    # ship it
```

## Directory Layout

```
~/.masque/
  config          # runtime config (preserved across updates)
  db/masque.db    # SQLite database (preserved)
  lib/            # shared libraries (refreshed by update.sh)
  log/            # log files (cleaned by update.sh)
  sock/           # IPC sockets (created at runtime)
  apps/           # per-app identity directories (preserved)
  i18n/           # personal translation overrides (preserved)

~/bin/
  masqued         # broker daemon
  squiz           # single-app dev runtime
  polyglot        # i18n CLI tool
  groucho         # admin app
  veneer          # GTK3 facade
  rapture         # Clay/Raylib facade
```

**update.sh** refreshes: `~/bin/*`, `~/.masque/lib/*`
**update.sh** preserves: config, DB, blueprints, i18n, logs (until --clear)
**setup.sh** creates: dirs, config, DB, systemd service — never overwrites existing
