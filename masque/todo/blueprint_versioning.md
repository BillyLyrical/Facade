# Blueprint Versioning and Resolution

> Status: Proposal — under discussion
> Date: 2026-07-12

## Principle

Apps send a blueprint name on registration. Masqued resolves the actual
blueprint text through a layered pipeline: user preferences in DB override
registered entries, which override filesystem defaults. The filesystem serves
as a cache of last resort. Version naming is human-readable, not functional —
the DB is the authority.

## App Identity

The app's identity is derived from its **full filesystem path**, not a
self-reported name. This prevents name collisions between different apps.

```
identity = app_name + "=" + sha256(full_path)[0:5]
```

Example: `/home/masque/bin/groucho` → `groucho=a3f2b`

Masqued computes this from the connection info. The app never sets its own
identity — masqued trusts the path, not the name.

### Why hash the path?

- Full path in directory name is unwieldy: `home/MrFred/apps/new/testing/version4/Clever-Clogs.py/`
- No hash at all allows collisions: two apps named "test" collide
- 5 hex chars (20 bits) gives ~1 million collision-free slots — plenty for a desktop system

### Why `=` delimiter?

`-` is ambiguous — it appears in both the identity separator and version names
(e.g. `groucho-admin-v0.1`). `=` cleanly separates name from metadata with
no parsing ambiguity.

## Storage Layout

```
~/.masque/blueprints/{identity}/{bp_name}={version}.masque
```

Example:
```
~/.masque/blueprints/groucho=a3f2b1c8/groucho-admin=v0.1.masque
~/.masque/blueprints/chieftan=56423723/chieftan=v1.0.0.masque
```

Users find blueprints by app name: `ls ~/.masque/blueprints/groucho=*`

## Blueprint Naming

```
{bp_name}={version}.masque
```

- Everything before `=` is the **logical name** (used for DB lookup)
- Everything after is **version** — human-readable label
- Version is for the user's benefit, not for resolution logic
- Examples: `admin=v0.1.masque`, `main=v2.3.0.masque`, `test.masque`

## DB Schema

The `blueprints` table maps identity + logical name to a pinned file:

```sql
CREATE TABLE blueprints (
    app_identity TEXT,     -- "groucho=a3f2b1c8"
    bp_name TEXT,          -- "admin" (logical, without version guff)
    file_path TEXT,        -- full path to .masque file
    checksum TEXT,         -- SHA256 of file contents
    facade TEXT,           -- preferred facade (or NULL for default)
    created_at TEXT,
    updated_at TEXT,
    PRIMARY KEY (app_identity, bp_name)
)
```

The DB does not track versions. It points to a specific file. The user
pins a version by pointing the DB entry at that file. Changing versions
means updating the `file_path` and `checksum`.

## Resolution Pipeline

When an app sends REGISTER with a blueprint name:

```
1. Compute app_identity from connection path
2. Look up (app_identity, bp_name) in DB
   → If found: use pinned file_path, verify checksum
   → If checksum mismatch: re-read file, update checksum
3. If not in DB: scan filesystem
   → ~/.masque/blueprints/{identity}/{bp_name}=*.masque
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

Masqued owns the blueprint cache. The cache IS the filesystem at
`~/.masque/blueprints/`. There is no separate cache layer — the
directory is both storage and cache.

### Invalidation

The cache invalidates when:

- **User edits** via groucho (DB entry updated, checksum changes)
- **App sends fresh blueprint** on re-registration (new text, new file)
- **File modified on disk** (mtime or checksum check at resolution time)

Checksum is the source of truth. If the file on disk differs from what
the DB recorded, masqued re-reads and updates the checksum.

## Filesystem Fallback (Stage 4)

When no DB entry exists, the filesystem is the fallback. The "last wins"
lexicographic sort means version naming matters for sort order:

```
admin=v0.1.masque    ← sorts first  (ls shows this first)
admin=v1.0.0.masque  ← sorts second
admin=v2.0.0.masque  ← sorts third  (picked — last wins)
```

Sort order matches `ls` output. Users can verify with `ls -1`.

For consistent sort order, version names should use zero-padded semver:
`v0.1.0`, `v1.0.0`, `v2.0.0` — not `v1`, `v2`, `test`.

This is a convention, not enforced. The DB pin is the real authority.
Filesystem fallback is for first-run before the user has configured prefs.

## App Side

Apps should NOT embed blueprint text in their source code. Instead:

1. App ships a `.masque` file alongside its binary
2. App reads the file at startup
3. App sends the file **path** (or logical name) on registration
4. Masqued resolves the blueprint

The app can also generate blueprints programmatically (for testing,
dynamic UIs, etc.) — in which case it sends inline text. This is the
exception, not the norm.

### Security: masqued does NOT read arbitrary file paths

If the app sends a path, masqued does NOT open that path. The path is
only used as a hint for DB/filesystem lookup. The actual file reading
happens within `~/.masque/blueprints/` — a directory masqued owns.

If the app sends inline text, masqued stores it in the cache directory
under the app's identity. The app never controls where files are written.

## User Workflow

1. Install app → app ships `.masque` file
2. App registers with masqued → blueprint resolved from filesystem
3. User opens groucho → sees registered blueprints
4. User pins a version → DB entry created, points to specific file
5. User can edit the pinned file → checksum updated on next resolution
6. User can override facade → DB entry includes facade preference

## Implementation Steps

### Phase 1: Identity and Storage

1. Add `app_identity` computation to masqued (sha256 of connection path)
2. Create `~/.masque/blueprints/{identity}/` on first registration
3. Copy/linked app's blueprint file into cache directory

### Phase 2: DB Resolution

4. Update `blueprints` table schema (add `app_identity`, `checksum`, `facade`)
5. Implement DB-first resolution in session.c
6. Add checksum verification on resolution

### Phase 3: Filesystem Fallback

7. Implement glob-based filesystem scan for `~/.masque/blueprints/{identity}/{name}=*.masque`
8. Lexicographic sort matching `ls` default order — last wins. User can run `ls -1` to see the same ordering and know which file masqued picks.

### Phase 4: Groucho Integration

9. Update groucho to show identity-based blueprint listings
10. Add "pin version" and "override facade" UI
11. Add "edit blueprint" button (opens file in $EDITOR)

### Phase 5: Cleanup

12. Remove old `logic_name`-based DB entries (migration)
13. Remove inline text as primary registration path (keep as fallback)
14. Update docs and spec
