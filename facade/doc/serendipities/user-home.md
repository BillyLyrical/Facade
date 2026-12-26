# Users' Home Serendipities (~/.facade)

> Extracted from `doc/install.md`, `src/admin/config/plan.md`, `src/broker/store/plan.md`

Everything lives under `~/.facade/`. One directory. One user. No root.
No `/etc`. No `/var`. No system services. Just a directory with files.

```
~/.facade/
├── config                  # INI config
├── facaded.pid             # PID file (facaderade script)
├── certs/                  # QUIC TLS material
├── db/facade.db            # SQLite database
├── include/                # installed SDK headers
├── lib/                    # shared libraries
├── log/                    # log files
├── sock/                   # IPC sockets
├── styles/                 # stylesheets
├── apps/                   # per-app identity directories
│   └── {name}={hash}/
│       ├── blueprints/     # versioned .face files
│       └── i18n/           # app translations
└── i18n/                   # global translation overrides
```

## The user owns everything

No root. No sudo. No system packages. No `/etc/facade/`. No
`/var/lib/facade/`. No systemd system services. Just `~/.facade/`.

This means:
- **Install is `mkdir`** — no package manager, no installer
- **Uninstall is `rm -rf`** — no residual files anywhere
- **No permission issues** — user owns every file
- **No system pollution** — nothing outside `$HOME`
- **Multi-user is free** — each user has their own `~/.facade/`

## FACADE_HOME is the single root

All paths derive from `$FACADE_HOME`. Defaults to `~/.facade`.

```c
const char *home = facade_home();  // $FACADE_HOME or ~/.facade
```

Config: `{home}/config`
Database: `{home}/db/facade.db`
Sockets: `{home}/sock/facaded.sock`
Blueprints: `{home}/apps/`

One environment variable. One root. Every path is relative to it.

This means:
- **Dev mode** — `export FACADE_HOME=test/tmp/.facade`
- **Testing** — each test gets its own isolated home
- **Multi-instance** — two terminals, two home dirs, two facadeds
- **Containers** — mount the home directory, everything works

## Defaults are derived from home

No config file needed for first run. All defaults are computed:

| Key | Default |
|-----|---------|
| `listen_uri` | `unix://{home}/sock/facaded.sock` |
| `face_uri` | `unix://{home}/sock/face.sock` |
| `db_path` | `{home}/db/facade.db` |
| `blueprint_dir` | `{home}/apps` |
| `font_size` | 14 |

Run `facaded` with no config and it works. The directory structure
IS the configuration.

This means:
- **Zero-config first run** — just create the directory and go
- **Config is optional** — only needed to override defaults
- **Self-documenting** — `ls ~/.facade/` shows what exists

## The directory structure is the API

Well-known paths. No registry, no service discovery, no configuration
to find things.

```
~/.facade/sock/facaded.sock  — the broker socket
~/.facade/sock/face.sock     — the face socket
~/.facade/sock/<stem>-<sid>-<nonce>.sock — app↔face channel (per session)
~/.facade/db/facade.db       — the database
~/.facade/apps/              — blueprints live here
```

Apps know where the broker is: `unix://{home}/sock/facaded.sock`.
Faces know where the face socket is: `unix://{home}/sock/face.sock`.
The face library composes the app-channel path under `{home}/sock/`; **facaded**
unlinks it when the face dies (kill / disconnect / startup sweep) — face
destroy is belt-and-suspenders (see install.md *Socket home policy*).
No lookup, no negotiation, no configuration parsing.

This means:
- **Predictable** — same paths on every machine
- **Scriptable** — `ls`, `find`, `grep` work on the tree
- **Inspectable** — human can browse the tree, understand the system
- **Debuggable** — `cat ~/.facade/log/facaded.log` shows everything

## Per-app identity directories

Each app gets its own directory: `~/.facade/apps/{name}={hash}/`

```
~/.facade/apps/groucho=4f8bc8c4/blueprints/groucho-0.2.4.face
~/.facade/apps/countdown=00d7c7ca/blueprints/countdown2.face
~/.facade/apps/facade-acme=38cbdc45/blueprints/...
```

The identity is computed from the executable path: `name=sha256(exe_path)[0:4] as 8 hex`.
The same app installed in two locations gets two identities.

This means:
- **No collisions** — two apps named "test" don't conflict
- **No spoofing** — identity comes from the kernel (SO_PEERCRED), not the app
- **Isolation** — each app's blueprints, translations, and cache are separate
- **Discoverable** — `ls ~/.facade/apps/` shows all registered apps

## The filesystem is the cache

Blueprints live on disk. The database points to them. The filesystem
IS the cache — no separate cache layer.

```
DB says: "groucho=admin, file=/home/user/.facade/apps/groucho=4f8bc8c4/blueprints/groucho-0.2.4.face"
Filesystem: the file exists at that path
```

Cache invalidation:
- **User edits** → checksum changes → re-read
- **App sends new text** → new file written → DB updated
- **File modified on disk** → mtime/checksum check at resolution time

This means:
- **No cache coherence problem** — the file IS the cache
- **Human-readable** — `cat ~/.facade/apps/groucho=4f8bc8c4/blueprints/groucho-0.2.4.face`
- **Editable** — user edits the file, facaded picks up changes
- **Versionable** — blueprints live in Git alongside the app

## File-based storage

Everything is files. Text files for blueprints, translations, config.
SQLite for the database. Sockets for IPC.

| Data | Format | Location |
|------|--------|----------|
| Config | INI | `{home}/config` |
| Blueprints | `.face` text | `{home}/apps/{identity}/blueprints/` |
| Translations | `.i18n` text | `{home}/apps/{identity}/i18n/` |
| Database | SQLite | `{home}/db/facade.db` |
| Sockets | UDS | `{home}/sock/` (broker + app-channel; never `/tmp`) |
| Logs | Text | `{home}/log/` |
| Libraries | `.so` | `{home}/lib/` |

This means:
- **Human-readable** — everything except the database is plain text
- **Editable** — user can edit blueprints, translations, config with any editor
- **Versionable** — text files go in Git
- **Debuggable** — `cat`, `grep`, `diff` work on everything
- **Portable** — copy the directory, everything works

## Preserved vs refreshable

Some files survive updates. Some are regenerated.

| Preserved | Refreshed |
|-----------|-----------|
| config | lib/*.so |
| db/facade.db | log/* |
| apps/*/blueprints/* | sock/* |
| i18n/* | — |

`update.sh` rebuilds and installs libs and binaries. Config, database,
blueprints, and translations are never touched by the build process.

This means:
- **Safe updates** — user data never lost
- **Reproducible** — rebuild from source, same result
- **Rollback** — keep old libs, restore from backup

## FACADE_HOME enables testing

Every test gets its own isolated home:

```bash
export FACADE_HOME=$REPO/test/tmp/.facade
```

The test creates its own config, database, blueprints. No interference
with the real installation. No cleanup needed — just `rm -rf` the
test home.

This means:
- **Tests are isolated** — no shared state between test runs
- **Tests are reproducible** — same home, same result
- **Tests are fast** — no network, no system services, just files
- **CI-friendly** — create home, run tests, destroy home

## Backup is `tar`

```bash
tar czf facade-backup.tar.gz ~/.facade/
```

Everything in one directory. One tar command. Restore on a new machine:

```bash
tar xzf facade-backup.tar.gz -C ~/
```

Config, database, blueprints, translations, everything. The user's
entire facade installation is one directory.

This means:
- **No scattered files** — nothing in `/etc`, `/var`, `/usr`
- **No database dumps** — SQLite file is a regular file
- **No service migration** — just copy the directory
- **Disaster recovery** — restore from backup, run facaded

## Multiple instances are trivial

Two terminals, two home dirs, two facadeds:

```bash
# Terminal 1
export FACADE_HOME=/tmp/facade-1
mkdir -p $FACADE_HOME/{sock,db,lib,log,apps,i18n}
facaded &

# Terminal 2
export FACADE_HOME=/tmp/facade-2
mkdir -p $FACADE_HOME/{sock,db,lib,log,apps,i18n}
facaded &
```

Two independent brokers. Two independent databases. Two independent
sets of blueprints. No conflicts. No shared state.

This means:
- **Development** — run test facaded alongside real one
- **Staging** — test config changes before production
- **Multi-tenant** — each customer gets their own home
- **Debugging** — reproduce issues in isolation

## No system services required

facaded runs as a user process. No daemon, no system service, no
root. Just a binary that listens on a socket.

```bash
facaded &  # that's it
```

systemd user services are optional (for boot-time startup). The
binary works without systemd.

For development without systemd, `facaderade` (installed to `~/bin/`)
provides pid-file management:

```bash
facaderade start      # start facaded, write pid file
facaderade stop       # SIGTERM → wait → SIGKILL
facaderade restart    # stop + start
facaderade status     # check if running
```

PID file at `~/.facade/facaded.pid`. Logs append to `~/.facade/log/`.
Same `$FACADE_HOME` contract — nothing outside the tree.

This means:
- **No root needed** — user installs and runs everything
- **No system pollution** — nothing in `/etc/systemd/`
- **No package manager** — copy binaries, run them
- **Containers** — just run the binary in the container
- **Dev-friendly** — facaderade for when systemd is in the way

## The user tree is the contract

Everything above the user tree (apps, faces, blueprints) is user
content. Everything below (config parsing, DB schema, file I/O) is
infrastructure.

The user tree is the single point of agreement. Config knows the
paths. Store knows the schema. Apps know the socket locations.
Blueprints know the directory layout.

If a file is in the tree, it's part of the system. If it's not,
it doesn't exist. No hidden files, no undocumented paths, no
implementation-specific locations. The tree is the truth.
