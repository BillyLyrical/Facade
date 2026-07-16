# Users' Home Serendipities (~/.masque)

> Extracted from `doc/install.md`, `src/config/plan.md`, `src/masqued/store/plan.md`

Everything lives under `~/.masque/`. One directory. One user. No root.
No `/etc`. No `/var`. No system services. Just a directory with files.

```
~/.masque/
├── config                  # INI config
├── masqued.pid             # PID file (masquerade script)
├── db/masque.db            # SQLite database
├── lib/                    # shared libraries
├── log/                    # log files
├── sock/                   # IPC sockets
├── styles/                 # stylesheets
├── apps/                   # per-app identity directories
│   └── {name}={hash}/
│       ├── blueprints/     # versioned .masque files
│       └── i18n/           # app translations
└── i18n/                   # global translation overrides
```

## The user owns everything

No root. No sudo. No system packages. No `/etc/masque/`. No
`/var/lib/masque/`. No systemd system services. Just `~/.masque/`.

This means:
- **Install is `mkdir`** — no package manager, no installer
- **Uninstall is `rm -rf`** — no residual files anywhere
- **No permission issues** — user owns every file
- **No system pollution** — nothing outside `$HOME`
- **Multi-user is free** — each user has their own `~/.masque/`

## MASQUE_HOME is the single root

All paths derive from `$MASQUE_HOME`. Defaults to `~/.masque`.

```c
const char *home = masque_home();  // $MASQUE_HOME or ~/.masque
```

Config: `{home}/config`
Database: `{home}/db/masque.db`
Sockets: `{home}/sock/masqued.sock`
Blueprints: `{home}/apps/`

One environment variable. One root. Every path is relative to it.

This means:
- **Dev mode** — `export MASQUE_HOME=tests/tmp/.masque`
- **Testing** — each test gets its own isolated home
- **Multi-instance** — two terminals, two home dirs, two masqueds
- **Containers** — mount the home directory, everything works

## Defaults are derived from home

No config file needed for first run. All defaults are computed:

| Key | Default |
|-----|---------|
| `listen_uri` | `unix://{home}/sock/masqued.sock` |
| `face_uri` | `unix://{home}/sock/face.sock` |
| `db_path` | `{home}/db/masque.db` |
| `blueprint_dir` | `{home}/apps` |
| `font_size` | 14 |

Run `masqued` with no config and it works. The directory structure
IS the configuration.

This means:
- **Zero-config first run** — just create the directory and go
- **Config is optional** — only needed to override defaults
- **Self-documenting** — `ls ~/.masque/` shows what exists

## The directory structure is the API

Well-known paths. No registry, no service discovery, no configuration
to find things.

```
~/.masque/sock/masqued.sock  — the broker socket
~/.masque/sock/face.sock     — the face socket
~/.masque/db/masque.db       — the database
~/.masque/apps/              — blueprints live here
```

Apps know where the broker is: `unix://{home}/sock/masqued.sock`.
Facades know where the face socket is: `unix://{home}/sock/face.sock.
No lookup, no negotiation, no configuration parsing.

This means:
- **Predictable** — same paths on every machine
- **Scriptable** — `ls`, `find`, `grep` work on the tree
- **Inspectable** — human can browse the tree, understand the system
- **Debuggable** — `cat ~/.masque/log/masqued.log` shows everything

## Per-app identity directories

Each app gets its own directory: `~/.masque/apps/{name}={hash}/`

```
~/.masque/apps/groucho=4d77c/blueprints/admin=v0.1.masque
~/.masque/apps/groucho=4d77c/blueprints/main=v2.0.masque
~/.masque/apps/counter=dead1/blueprints/counter=v1.0.masque
```

The identity is computed from the executable path: `name=fnv1a(exe_path)[0:5]`.
The same app installed in two locations gets two identities.

This means:
- **No collisions** — two apps named "test" don't conflict
- **No spoofing** — identity comes from the kernel (SO_PEERCRED), not the app
- **Isolation** — each app's blueprints, translations, and cache are separate
- **Discoverable** — `ls ~/.masque/apps/` shows all registered apps

## The filesystem is the cache

Blueprints live on disk. The database points to them. The filesystem
IS the cache — no separate cache layer.

```
DB says: "groucho=admin, file=/home/user/.masque/apps/groucho=4d77c/blueprints/admin=v0.1.masque"
Filesystem: the file exists at that path
```

Cache invalidation:
- **User edits** → checksum changes → re-read
- **App sends new text** → new file written → DB updated
- **File modified on disk** → mtime/checksum check at resolution time

This means:
- **No cache coherence problem** — the file IS the cache
- **Human-readable** — `cat ~/.masque/apps/groucho=4d77c/blueprints/admin=v0.1.masque`
- **Editable** — user edits the file, masqued picks up changes
- **Versionable** — blueprints live in Git alongside the app

## File-based storage

Everything is files. Text files for blueprints, translations, config.
SQLite for the database. Sockets for IPC.

| Data | Format | Location |
|------|--------|----------|
| Config | INI | `{home}/config` |
| Blueprints | `.masque` text | `{home}/apps/{identity}/blueprints/` |
| Translations | `.i18n` text | `{home}/apps/{identity}/i18n/` |
| Database | SQLite | `{home}/db/masque.db` |
| Sockets | UDS | `{home}/sock/` |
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
| db/masque.db | log/* |
| apps/*/blueprints/* | sock/* |
| i18n/* | — |

`update.sh` rebuilds and installs libs and binaries. Config, database,
blueprints, and translations are never touched by the build process.

This means:
- **Safe updates** — user data never lost
- **Reproducible** — rebuild from source, same result
- **Rollback** — keep old libs, restore from backup

## MASQUE_HOME enables testing

Every test gets its own isolated home:

```bash
export MASQUE_HOME=/home/masque/dev/Masque/tests/tmp/.masque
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
tar czf masque-backup.tar.gz ~/.masque/
```

Everything in one directory. One tar command. Restore on a new machine:

```bash
tar xzf masque-backup.tar.gz -C ~/
```

Config, database, blueprints, translations, everything. The user's
entire masque installation is one directory.

This means:
- **No scattered files** — nothing in `/etc`, `/var`, `/usr`
- **No database dumps** — SQLite file is a regular file
- **No service migration** — just copy the directory
- **Disaster recovery** — restore from backup, run masqued

## Multiple instances are trivial

Two terminals, two home dirs, two masqueds:

```bash
# Terminal 1
export MASQUE_HOME=/tmp/masque-1
mkdir -p $MASQUE_HOME/{sock,db,lib,log,apps,i18n}
masqued &

# Terminal 2
export MASQUE_HOME=/tmp/masque-2
mkdir -p $MASQUE_HOME/{sock,db,lib,log,apps,i18n}
masqued &
```

Two independent brokers. Two independent databases. Two independent
sets of blueprints. No conflicts. No shared state.

This means:
- **Development** — run test masqued alongside real one
- **Staging** — test config changes before production
- **Multi-tenant** — each customer gets their own home
- **Debugging** — reproduce issues in isolation

## No system services required

masqued runs as a user process. No daemon, no system service, no
root. Just a binary that listens on a socket.

```bash
masqued &  # that's it
```

systemd user services are optional (for boot-time startup). The
binary works without systemd.

For development without systemd, `~/.masquerade` provides pid-file
management:

```bash
~/.masque/masquerade start     # start masqued, write pid file
~/.masque/masquerade stop      # SIGTERM → wait → SIGKILL
~/.masque/masquerade restart   # stop + start
~/.masque/masquerade status    # check if running
```

PID file at `~/.masque/masqued.pid`. Logs append to `~/.masque/log/`.
Same `$MASQUE_HOME` contract — nothing outside the tree.

This means:
- **No root needed** — user installs and runs everything
- **No system pollution** — nothing in `/etc/systemd/`
- **No package manager** — copy binaries, run them
- **Containers** — just run the binary in the container
- **Dev-friendly** — masquerade for when systemd is in the way

## The user tree is the contract

Everything above the user tree (apps, facades, blueprints) is user
content. Everything below (config parsing, DB schema, file I/O) is
infrastructure.

The user tree is the single point of agreement. Config knows the
paths. Store knows the schema. Apps know the socket locations.
Blueprints know the directory layout.

If a file is in the tree, it's part of the system. If it's not,
it doesn't exist. No hidden files, no undocumented paths, no
implementation-specific locations. The tree is the truth.
