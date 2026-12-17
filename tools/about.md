# Facade Tools

Helper scripts for running, testing, and deploying Facade.

All scripts respect `$FACADE_HOME` (defaults to `~/.facade`) and `$REPO`
(defaults to `~/dev/Facade`).

**Install and build:** [`INSTALL`](../INSTALL) — packages, siblings, `make nng`,
`setup.sh` / `update.sh`, verify. Single source of truth.
**Runtime config / face registry:** [`facade/doc/install.md`](../facade/doc/install.md)
**First window:** [`LETS_GET_STARTED.md`](../LETS_GET_STARTED.md)

---

## Scripts

### setup.sh — first-time environment (batch)

Dirs, default config, pre-init SQLite DB, seed `font_types` + faces from
`~/bin`, install libs to `$FACADE_HOME/lib/`, install systemd user unit.

```bash
tools/setup.sh
FACADE_HOME=/other/path tools/setup.sh
```

Idempotent — skips existing config/DB. **No display, no facaded, no wizard.**
First-run split (setup · facade-wiz · groucho): [`INSTALL`](../INSTALL) §6 ·
[`facade/doc/install.md`](../facade/doc/install.md).

### facade-wiz — optional interactive first-run (squiz)

`apps/facade-wiz/` — without facaded/systemd/admin. Ensures setup ran, collects
face / font_size / style / i18n, writes same config/DB, exits. Does not enable
systemd or replace groucho. Details: `apps/facade-wiz/plan.md`.
Commands: [`INSTALL`](../INSTALL) §6.

### update.sh — rebuild and restart (daily driver)

Stop processes, rebuild, install libs → `$FACADE_HOME/lib/`, bins → `~/bin/`,
clean logs, restart facaded. Build order and manual steps:
[`INSTALL`](../INSTALL) §5.

```bash
tools/update.sh
```

Optional deps not in core build: `libjansson-dev` (facade-acme) — see INSTALL §1.

### clean.sh — artifacts and logs

Removes `.o`, built binaries in-tree, and log files
(`$FACADE_HOME/log/*.log`, `test/tmp/veneer-*.log`, `~/dev/tmp/veneer-*.log`).

```bash
tools/clean.sh
```

### logs.sh — view or clear logs

```bash
tools/logs.sh              # last 20 lines of all logs
tools/logs.sh facaded      # tail -f facaded
tools/logs.sh groucho
tools/logs.sh veneer
tools/logs.sh --clear      # delete all log files
```

Locations: `$FACADE_HOME/log/{facaded,groucho}.log`,
`~/dev/tmp/{veneer,rapture}-*.log`. Also
[`facade/doc/install.md`](../facade/doc/install.md) → Logging.

### i18n.sh — translations via polyglot

```bash
tools/i18n.sh index              # 00INDEX from [about] sections
tools/i18n.sh list
tools/i18n.sh import-all         # bundled packs → DB
tools/i18n.sh import en.i18n
tools/i18n.sh import i18n/
tools/i18n.sh zip                # facade-i18n.i18nz
tools/i18n.sh zip ~/out.i18nz
```

### test.sh — test suites

```bash
tools/test.sh           # all
tools/test.sh parse
tools/test.sh i18n
tools/test.sh python
tools/test.sh go
```

Lifecycle: `make -C test/lifecycle test` (expect 20 passed). Long jobs:
`~/bin/suck`.

### test_harness.sh — dev FACADE_HOME

Isolated home at `test/tmp/.facade`; starts facaded + groucho.

```bash
tools/test_harness.sh              # setup + start
tools/test_harness.sh setup|start|stop|log|status|env
```

### facade-identity — app identity CLI

Shares `facade/src/identity_hash.h` with the broker. Output `name=hash[0:8]`.

```bash
make -C tools
./tools/facade-identity ~/bin/groucho   # → groucho=4f8bc8c4
make -C tools install                   # optional → ~/bin/
```

Usage context: [`LETS_GET_STARTED.md`](../LETS_GET_STARTED.md) §2.

### migrate_dirs.sh — old blueprints layout

One-time move from `~/.facade/blueprints/{app}/` to
`~/.facade/apps/{name}=manual/blueprints/`. Re-pin via groucho after.

```bash
tools/migrate_dirs.sh
```

### deploy.sh — remote machine

rsync/ssh binaries, libs, tools; stop remote services, sync, setup, restart.
Preserves remote config, DB, i18n, blueprints.

```bash
tools/deploy.sh user@host
tools/deploy.sh user@host --dev    # also sync repo
```

Needs ssh keys + gcc/make/sqlite3 on remote. Peer config after deploy:
[`facade/doc/demo_peer.md`](../facade/doc/demo_peer.md).

---

## Common Workflows

**Daily development:**
```bash
tools/update.sh
tools/logs.sh facaded
```

**Testing i18n:**
```bash
tools/clean.sh && tools/update.sh
tools/i18n.sh import-all
tools/logs.sh groucho
```

**Fresh machine:** [`INSTALL`](../INSTALL) (packages → siblings → nng →
setup/update → verify).

**Deploy:**
```bash
tools/update.sh
tools/deploy.sh user@other-host
```

---

## Layout (runtime)

```
~/.facade/     FACADE_HOME — config, db, lib, log, sock, styles, apps, i18n
~/bin/         facaded, squiz, polyglot, groucho, veneer, rapture, apps
```

**update.sh** refreshes `~/bin/*`, `~/.facade/lib/*` · preserves config, DB,
blueprints, i18n. **setup.sh** creates dirs/config/DB/unit — never overwrites
existing. Full tree: [`facade/doc/install.md`](../facade/doc/install.md).
