# Blueprint Versioning and Resolution

> Status: **Shipped** (old resolution pipeline) — superseded in part by
> `todo/blueprint_install.md` which adds mode-tagged REGISTER, import policy,
> and `source` tracking. This doc describes what exists today; the install
> doc describes what comes next.
> Date: 2026-07-12 (updated status)

## Principle

Apps send a blueprint name on registration. Facaded resolves the actual
blueprint text through a layered pipeline: user preferences in DB override
registered entries, which override filesystem defaults. The filesystem serves
as a cache of last resort. Version naming is human-readable, not functional —
the DB is the authority.

## App Identity (REQUIRED)

The app's identity is derived from its **full filesystem path**, not a
self-reported name. This prevents name collisions and spoofing between
different apps.

```
identity = app_name + "=" + sha256(exe_path)[0:4] as 8 hex chars
```

Example: `/home/facade/bin/groucho` → `groucho=a3f2b1c8`

**Facaded computes this automatically from the connection's peer PID.**
The app never sets its own identity — facaded trusts `/proc/{pid}/exe`,
not the name the app claims.

### Why hash the path?

- Full path in directory name is unwieldy: `home/MrFred/apps/new/testing/version4/Clever-Clogs.py/`
- No hash at all allows collisions: two apps named "test" collide
- 8 hex chars (32 bits, first 4 bytes of SHA-256) gives ~4 billion collision-free slots

### Why `=` delimiter?

`-` is ambiguous — it appears in both the identity separator and version names
(e.g. `groucho-admin-v0.1`). `=` cleanly separates name from metadata with
no parsing ambiguity.

### Enforcement

The identity is computed once at HELLO time and stored on the session.
All blueprint operations (resolution, DB lookup, filesystem scan) use the
identity, never the raw app name. If the PID cannot be resolved (e.g. on
non-Linux systems), facaded falls back to name-only identity with a warning.

## Storage Layout (REQUIRED)

```
~/.facade/apps/{identity}/blueprints/{bp_name}={version}.face
```

Example:
```
~/.facade/apps/groucho=4d77c/blueprints/admin=v0.1.face
~/.facade/apps/groucho=4d77c/blueprints/main=v2.0.face
~/.facade/apps/chieftan=56423/blueprints/main=v1.0.0.face
```

Users find blueprints by app name: `ls ~/.facade/apps/groucho=*/blueprints/`

The identity directory is **mandatory**. Blueprints stored outside the
identity directory are not discovered by the filesystem fallback.

## Blueprint Naming

```
{bp_name}={version}.face
```

- Everything before `=` is the **logical name** (used for DB lookup)
- Everything after is **version** — human-readable label
- Version is for the user's benefit, not for resolution logic
- Examples: `admin=v0.1.face`, `main=v2.3.0.face`, `test.face`

## DB Schema (REQUIRED)

The `blueprints` table maps identity + logical name to a pinned file:

```sql
CREATE TABLE blueprints (
    app_identity TEXT,     -- "groucho=a3f2b1c8" (computed, never self-reported)
    bp_name TEXT,          -- "admin" (logical, without version guff)
    file_path TEXT,        -- full path to .face file
    checksum TEXT,         -- SHA256 of file contents
    face TEXT,           -- preferred face (or NULL for default)
    created_at TEXT,
    updated_at TEXT,
    PRIMARY KEY (app_identity, bp_name)
)
```

The DB does not track versions. It points to a specific file. The user
pins a version by pointing the DB entry at that file. Changing versions
means updating the `file_path` and `checksum`.

**The DB key is the computed identity, never the raw app name.**

## Resolution Pipeline (REQUIRED)

When an app sends REGISTER with a blueprint name:

```
1. Compute app_identity from /proc/{pid}/exe via SO_PEERCRED
2. Look up (app_identity, bp_name) in DB
   → If found: use pinned file_path, verify checksum
   → If checksum mismatch: re-read file, update checksum
3. If not in DB: scan filesystem
   → ~/.facade/apps/{identity}/blueprints/{bp_name}=*.face
   → Lexicographic sort, last wins (highest version number)
4. If nothing found and app sent inline text: use text directly
5. If none of the above: error — no blueprint configured
```

### Precedence

| Priority | Source | Authority |
|----------|--------|-----------|
| 1 | DB entry (user-pinned via groucho) | User |
| 2 | Filesystem (last lex match) | Convention |
| 3 | App's inline text (registration only) | App |
| 4 | Error | — |

User always wins. DB is the mechanism.

## Cache Ownership

Facaded owns the blueprint cache. The cache IS the filesystem at
`~/.facade/apps/{identity}/blueprints/`. There is no separate cache layer — the
directory is both storage and cache.

### Invalidation

The cache invalidates when:

- **User edits** via groucho (DB entry updated, checksum changes)
- **App sends fresh blueprint** on re-registration (new text, new file)
- **File modified on disk** (mtime or checksum check at resolution time)

Checksum is the source of truth. If the file on disk differs from what
the DB recorded, facaded re-reads and updates the checksum.

## Filesystem Fallback

When no DB entry exists, the filesystem is the fallback. The "last wins"
lexicographic sort means version naming matters for sort order:

```
admin=v0.1.face    ← sorts first  (ls shows this first)
admin=v1.0.0.face  ← sorts second
admin=v2.0.0.face  ← sorts third  (picked — last wins)
```

Sort order matches `ls` output. Users can verify with `ls -1`.

For consistent sort order, version names should use zero-padded semver:
`v0.1.0`, `v1.0.0`, `v2.0.0` — not `v1`, `v2`, `test`.

This is a convention, not enforced. The DB pin is the real authority.
Filesystem fallback is for first-run before the user has configured prefs.

## App Side

Apps should NOT embed blueprint text in their source code. Instead:

1. App ships a `.face` file alongside its binary
2. App reads the file at startup
3. App sends the file **path** (or logical name) on registration
4. Facaded resolves the blueprint

The app can also generate blueprints programmatically (for testing,
dynamic UIs, etc.) — in which case it sends inline text. This is the
exception, not the norm.

### Security: facaded reads only within its home

If the app sends a path, facaded may read it **only for import/copy** into
`~/.facade/apps/{identity}/blueprints/` (see `todo/blueprint_install.md`).
It never executes the path, never symlinks external trees into the home.
After import, all resolution reads from the identity directory only.

If the app sends inline text, facaded stores it in the cache directory
under the app's identity. The app never controls where files are written.

## User Workflow

1. Install app → app ships `.face` file
2. App registers with facaded → identity computed from PID, blueprint resolved
3. User opens groucho → sees registered blueprints by identity
4. User pins a version → DB entry created, points to specific file
5. User can edit the pinned file → checksum updated on next resolution
6. User can override face → DB entry includes face preference

## Implementation

### Phase 1: Identity and Storage ✅

1. `bp_compute_identity()` — reads `/proc/{pid}/exe`, hashes with SHA-256 (first 4 bytes → 8 hex)
2. Identity stored on session as `app_identity` field
3. Filesystem scan uses `{identity}/` directories

### Phase 2: DB Resolution ✅

4. DB lookup uses `(app_identity, bp_name)` composite key
5. `bp_resolve()` implements the full pipeline
6. File reading from pinned paths

### Phase 3: Filesystem Fallback ✅

7. Glob-based scan of `{blueprint_dir}/{identity}/{name}=*.face`
8. Lexicographic sort matching `ls` default order — last wins

### Phase 4: Groucho Integration ✅

9. Groucho shows identity-based blueprint listings
10. Pin and face override UI

### Phase 5: Checksum and Migration ✅

11. SHA256 checksum computed at resolution time (`sha256.h`)
12. DB `blueprints` table migrated: `app_identity`, `bp_name`, `file_path`, `checksum`, `face`, `updated_at`
13. `bp_resolve()` verifies checksum, re-reads and updates on mismatch
14. `store_blueprint_save()` computes checksum when writing files
15. Old `logic_name`-based entries migrated to `app_identity`-based

### Phase 6: Future

See `todo/blueprint_install.md` for the next phase of work: mode-tagged
REGISTER, import policy (`always`/`never`), `source` column, and install UX.
This doc's pipeline is shipped; the install doc extends it.
