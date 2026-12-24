# Blueprint install, identity, and delivery — design

> Status: **Design (proposal)** — not implemented  
> Date: 2026-12-13  
> Related: `doc/blueprint_versioning.md` (old resolution pipeline — shipped),  
> `src/broker/blueprint/plan.md`, `src/broker/store/blueprint.c`, `facade/src/identity_hash.h`

## Current state (implementation status)

| Piece | State |
|-------|-------|
| `identity_hash.h` + `bp_compute_identity()` | **Shipped** — broker computes identity from `/proc/{pid}/exe` on REGISTER |
| `tools/facade-identity` CLI | **Shipped** — same header, one algorithm |
| DB `(app_identity, bp_name)` resolution | **Shipped** — old pipeline (see `blueprint_versioning.md`) |
| Filesystem fallback scan | **Shipped** — glob `{identity}/{name}=*.face`, last lex wins |
| `store_blueprint_save()` import primitive | **Shipped** — writes under identity tree + DB row |
| Mode-tagged REGISTER (`register_name/path/text`) | **Not shipped** — still one heuristic `facade_bind_register(b, s)` |
| `source` column (cache/pin/external) | **Not shipped** |
| `blueprint_import` config policy | **Not shipped** |
| Import pipeline with policy | **Not shipped** |
| Install UX (setup.sh seeding, CLI tool) | **Not shipped** |
| Consent UI (`ask`) | **Deferred past v1** |

Phases 1–2 of this doc are the next implementation work. Phase 0 decisions
are locked (checkboxes below). The old resolution pipeline works but lacks
mode tagging, import policy, and `source` tracking — those are what this doc adds.

## Problem

Today an app only works against facaded if someone has already copied its
`.face` file into `~/.facade/apps/<name>/` (or the app reads the file itself
and sends **inline text** on REGISTER). There is no single, supported install
process. Identity is the bare HELLO name, so two apps named `test` clobber
each other. Docs claim `name=hash(exe_path)`; code does not.

We need one clean process that supports:

1. Copying an app’s blueprint into `~/.facade/`
2. Path-hashed unique app identities
3. Blueprint as **text** (discouraged, allowed)
4. Blueprint as **(relative) path** — broker may ask the user before caching
5. Broker holding **paths and/or whole blueprints** in the DB

All of these are valid delivery modes; the design must rank them, not pick
only one.

---

## Goals

| Goal | Why |
|------|-----|
| Unique, non-spoofable app identity | Two apps must not share blueprint/i18n/style dirs |
| User-owned cache under `~/.facade/` | Pin, edit, version, i18n without touching the package |
| App package remains source of truth for *shipping* | Install = copy/import, not “app must pre-install” |
| Broker never executes app-supplied paths | Security: read/import only, never load as code |
| One resolution pipeline | Same rules for name / path / text / pin |
| Stable across reinstall to same path | Identity keyed on resolved exe path |

## Non-goals

- Changing the `.face` markup language
- Multi-user / system-wide install (`/usr/share/facade/…`) — future
- Replacing groucho as the pin UI
- Editing `facade/spec/` (wire opcodes need separate approval)

---

## Concepts

### Blueprint vs face

- **Blueprint** — `.face` UI definition (what apps ship).
- **Face** — renderer process (veneer, flintlock, cockpit, …).

This design is only about **blueprints** and **app identity**.

### Identity

**Normative hash: `facade/src/identity_hash.h`.** Both `bp_compute_identity`
and the `tools/facade-identity` CLI include it — one algorithm, no fork.
Unit tests compare broker output to the CLI for the same resolved path.

```c
/* identity_hash.h (essence) */
/*   path = resolved absolute path (realpath / /proc/pid/exe) */
/*   name = basename(path) */
/*   hash = sha256(path)[0:4] as 8 lowercase hex */
/*   id   = name + "=" + hash */
```

```
identity = basename(resolved_exe) + "=" + sha256(resolved_exe_path)[0:4]hex
```

- Computed **only** by facaded from `SO_PEERCRED` → `/proc/{pid}/exe`
  → resolved path → SHA-256 (same header as `facade-identity`).
- App’s HELLO `app_name` is a **label** for logs/UI, not the storage key.
- Fallback if PID/exe unavailable: `name=00000000` + warn (never bare name alone).
- Was FNV-1a 32-bit / 5 hex (`tools/identity.sh`); replaced per PLAN.md Phase 5.
  `tools/setup.sh` migrates existing `~/.facade/apps/*={5hex}` dirs + DB rows.

Examples:

| Binary path | Identity |
|-------------|----------|
| `/home/clam/bin/groucho` | `groucho=4f8bc8c4` (from live `facade-identity`) |
| `/home/clam/dev/Facade/Facade/apps/countdown/countdown` | `countdown=…` |
| `/opt/other/bin/countdown` | `countdown=…` (different hash — no clobber) |

**Optional UX symlink** (setup/tools, not required by broker):

```
~/.facade/apps/groucho  →  groucho=4f8bc8c4
```

so `ls ~/.facade/apps/` stays readable. Broker always uses the hashed form
for DB keys and default paths; `bp_dir_for_app` already falls back to
`{name}=*` scan.

**Tradeoff accepted:** moving/reinstalling the binary to a new path changes
identity (orphaned blueprints under the old hash). Mitigation: store
`exe_path` on the session and (optionally) on a small `apps` table so groucho
can offer “migrate identity” later. Bare-name-only is rejected: collisions
and spoofing.

### Storage layout (facade-owned)

```
~/.facade/apps/{identity}/
  blueprints/
    {bp_name}={version}.face    # or {bp_name}.face for unversioned
  config                         # optional per-app prefs (existing)
  i18n/                          # app source + personal overrides
```

**i18n is part of install** (same pass as blueprints):

```
~/.facade/i18n/my_very_own.i18n                 # global personal (level 1)
~/.facade/apps/{identity}/i18n/app.i18n         # app source (level 0)
~/.facade/apps/{identity}/i18n/my_very_own.i18n # per-app personal (level 2)
```

When importing/caching an app, also copy any shipped `.i18n` into
`apps/{identity}/i18n/` (map package `en.i18n` → `app.i18n` if that is the
app’s source language file). Do **not** write user personal files from the
app path — only `~/.facade/i18n/` and `…/my_very_own.i18n` are user-owned.

Everything the broker resolves for a session lives **under this tree** or is
imported into it. facaded owns writes here.

### DB (`blueprints` table) — paths and optional blobs

Existing columns are enough for **path + pin**:

```sql
app_identity TEXT NOT NULL,
bp_name      TEXT NOT NULL,
file_path    TEXT NOT NULL,   -- absolute path facaded may read
checksum     TEXT,            -- sha256 of file contents
face         TEXT,            -- optional preferred face id
-- proposed:
source       TEXT,            -- 'cache' | 'pin' | 'external'  (default cache)
updated_at   ...
PRIMARY KEY (app_identity, bp_name)
```

| `source` | Meaning of `file_path` |
|----------|------------------------|
| `cache` | Copy under `apps/{identity}/blueprints/` (normal install) |
| `pin` | User-pinned path (may be outside cache; still facaded-readable) |
| `external` | App-supplied path, **not** copied (discouraged; see modes) |

**Whole blueprint in DB (optional, phase 2):** add nullable `content BLOB`.
Resolution order uses `content` before `file_path` when both set. Not required
for v1 — file under `~/.facade` is already “held by the broker’s home”.
Recommendation: **v1 = path + checksum only**; blobs only if we need
offline/export or atomic multi-file blueprints later.

`store_blueprint_save()` already writes text into the identity tree and pins
a row — that is the **import** primitive.

---

## Delivery modes (REGISTER)

Three modes, all valid. Wire must **tag** them; do not infer from `/` or `[`.

### Proposed REGISTER payload (conceptual)

After HELLO, REGISTER carries a mode + value:

| Mode | Value | Status |
|------|-------|--------|
| `name` | logical name e.g. `admin` | **Preferred** for installed apps |
| `path` | absolute or exe-relative path to `.face` | **Preferred** for first run / dev |
| `text` | raw blueprint source | **Allowed, discouraged** |

Backward compatible fallback (transition): if the string contains `[` or
starts with typical markup, treat as `text`; if it looks like a path ending
in `.face`, treat as `path`; else `name`. New bind API should be explicit:

```c
/* conceptual — final names for implementation PR */
facade_bind_register_name(b, "admin");
facade_bind_register_path(b, "blueprints/admin=v0.1.face"); /* relative to exe dir */
facade_bind_register_text(b, bp_text); /* discouraged */
```

Keep `facade_bind_register(b, s)` as the heuristic wrapper during migration.

### Path resolution rules

1. If value is absolute → use as-is (after `realpath`).
2. If relative → resolve against **`dirname(/proc/pid/exe)`**, not cwd  
   (cwd is unstable; package layout is “next to the binary”).
3. Broker **reads** the file only to hash/copy. Never `dlopen`, never pass
   path to a shell.
4. Reject if not a regular file or not readable → REGISTER error.

Relative example:

```
/home/clam/bin/countdown          # exe
/home/clam/bin/../share/...       # not assumed
# app sends: "countdown.face"
# resolved:  dirname(exe) + "/countdown.face"
```

Apps that ship blueprint beside the binary send the basename. Apps with a
package dir send a path relative to that dir **or** compute absolute at
startup (still fine).

### Text mode

- Allowed for tests, squiz demos, dynamic UI.
- Discouraged for shipped apps: user cannot see/edit a stable file unless we
  import it (below).
- Never trusted as identity or as a write path outside the identity tree.

---

## Install / cache process

### Config

```ini
[broker]
# What to do when REGISTER brings path or text and no usable cache/pin yet
blueprint_import = ask    # ask | always | never
```

Default for demo/dev: **`always`** (no UI friction).  
Default for “production” intent: **`ask`** once consent UX exists.

### Pipeline on REGISTER

```
                 ┌─────────────────────────────────────┐
 REGISTER mode   │                                     │
 ───────────────▶│  1. DB pin (identity, bp_name)       │
                 │     hit + checksum ok → use file     │
                 ├─────────────────────────────────────┤
                 │  2. Cache file under identity        │
                 │     hit + checksum ok → use file     │
                 ├─────────────────────────────────────┤
                 │  3. No text yet and mode=path        │
                 │     → resolve path → import? (policy)
                 ├─────────────────────────────────────┤
                 │  4. No text yet and mode=text        │
                 │     → import? (policy)               │
                 ├─────────────────────────────────────┤
                 │  5. Filesystem scan name=*.face      │
                 ├─────────────────────────────────────┤
                 │  6. Use inline/path text in-memory   │
                 │     (if import=never or ask declined)│
                 └─────────────────────────────────────┘
```

**Precedence (authority):**

1. **User pin** (`source=pin` or explicit groucho edit)  
2. **Cache** under identity (imported copy + checksum)  
3. **External path** (`source=external`, only if policy allows no-import)  
4. **Inline text** (session memory; optional auto-import)  
5. Error — no blueprint

User always wins. Package is default for first run. Cache is the durable
middle. Text is last resort for content.

### Import (copy into `~/.facade`)

When policy is `always`, or user answers **Yes** on `ask`:

1. Read source (path file, or text buffer).
2. Compute sha256.
3. Destination:  
   `~/.facade/apps/{identity}/blueprints/{bp_name}={version}.face`  
   - `bp_name` from REGISTER name, or basename sans `.face`, or `main` fallback.  
   - `version` from filename if present, else `v0.0.0` / timestamp — keep
     human-readable; DB does not depend on it.
4. **Also install i18n** if the package ships any: copy `.i18n` →  
   `~/.facade/apps/{identity}/i18n/app.i18n` (source) and leave  
   `my_very_own.i18n` for the user. Global pack remains `~/.facade/i18n/`.
5. If destination exists and checksum differs:  
   - **Do not clobber a `pin`.**  
   - If existing is `cache` and new checksum differs → update file + row  
     (package won / refresh), or keep and warn — **choose: refresh cache,
     keep pin**.
6. `store_blueprint_add(..., source='cache', checksum)`.
7. Continue resolution from the cache file.

When policy is `never`: use path/text in memory only; log that pin/i18n may
be unavailable until import.

When policy is `ask`: same as never until consent; consent → import as above.
Consent may be remembered per `(identity, bp_name)` in DB
(`blueprints.source` or a tiny `import_consent` table) so the user is not
nagged every launch.

### Asking the user — **groucho page deferred for v1**

**Decision (2026-12-13):** No groucho “this app is presenting a new blueprint —
shall we cache it?” page in v1. Import policy is config-only (`always` /
`never`). Wire stays tagged so `ask` can land later without redesigning REGISTER.

| Phase | Mechanism |
|-------|-----------|
| **v1** | `blueprint_import = always` or `never`; log line `IMPORT: cached …`. **No groucho consent UI.** |
| **v2 (deferred)** | Groucho page: pending imports list — “App X (identity) offers `bp` from path/text — Cache / Skip / Always”. Approve → `store_blueprint_save` + `source=cache`. Persist choice per `(identity, bp_name)` so the user is not nagged every launch. |
| **v2 alt (also deferred)** | Face modal (reuse `CMD_PROMPT_REOPEN`-style prompt): “Cache blueprint X from Y?” Yes/No while the surface is up. |

**v1 default:** `blueprint_import = always` for demo/dev friction-free path.
If a machine needs opt-out before v2 UI exists: set `never` in config and
import deliberately via admin/tools (below).

**v2 groucho page scope (when built):**
- Surface only when REGISTER (or admin add) would create a **new** cache row
  or change checksum under an identity the user has not consented to.
- Actions: Cache once · Always for this app · Skip (stay external/text).
- Not a general blueprint browser — that stays the existing Apps/Faces tabs;
  this page is consent only.

### Explicit “copy my blueprint” (admin / tools)

Also support deliberate install without a running app:

- **groucho / admin:** `CMD_ADD_BLUEPRINT` already can `store_blueprint_save`.
- **CLI (optional):** `facade-import-blueprint /path/to/foo.face --as name`
  → computes identity from a given exe path via `facade/src/identity_hash.h`
  copies into cache, inserts row (`source=cache` or `pin`).

That covers “we want to be able to copy an app’s blueprint to `~/.facade/`”
as a first-class operation, not only a side effect of REGISTER.

---

## What the broker holds in the DB

| Data | v1 | Later |
|------|----|-------|
| `(identity, bp_name) → file_path` | yes | |
| checksum | yes | |
| `source` (cache/pin/external) | yes | |
| `face` preference | yes (existing) | |
| `exe_path` per identity (apps table) | optional | migration helper |
| full blueprint `content` blob | no | only if needed |
| import consent flag | implicit via source | explicit if `ask` |

Broker **does** hold authority to resolve blueprints; it **does not** need to
hold every byte in SQLite if the file lives under its home.

---

## Security rules (invariants)

1. Identity from peer PID / exe path — never from HELLO string alone.
2. Broker reads only: (a) files under `blueprint_dir`, (b) paths supplied on
   REGISTER **for import copy**, never for execution.
3. Writes only under `blueprint_dir/{identity}/…` (and DB).
4. Never follow REGISTER paths into `~/.ssh`, etc. for *storage*; copy
   content in, don’t symlink external trees into the home.
5. Checksum on every cached/pinned file; mismatch → log + policy (refresh
   cache / keep pin).
6. `text` mode cannot set `file_path` outside identity tree.

---

## Compatibility / migration

| Current state | Action |
|---------------|--------|
| `app_identity = app_name` in DB | On HELLO, if row’s identity has no `=`, treat as legacy; migrate on first successful hashed identity match via optional `exe_path`, or leave and re-import |
| `~/.facade/apps/groucho/` flat dirs | Keep; `bp_dir_for_app` already scans `name=*`; tools may `ln -s groucho groucho=hash` |
| Apps reading `.face` themselves + text REGISTER | Keep working (text mode); encourage path/name later |
| `logic_registrations.logic_name` bare | Separate concern: face preference key should eventually use identity or stay as stable “app label” — **out of scope** except: resolve face by label first, then identity |
| Docs (`ai_intro`, `facade.h` comments) | Update to match after implementation |

`setup.sh` bootstrap should:

1. Seed faces (existing).
2. For each known app binary in `~/bin` (or explicit list): compute identity,
   ensure `apps/{identity}/blueprints/`, copy shipped `.face` if present,
   insert `source=cache` row.
3. Optionally create `name → name=hash` symlink.

---

## Resolution vs face selection (unchanged boundary)

- **Blueprint** identity/path/text → this design.
- **Which face** (veneer vs flintlock): still  
  `logic_registrations` / config `[face] default` via `resolve_app_face`.  
  Do not overload blueprint install with face choice; `blueprints.face` column
  remains optional override.

---

## Implementation phases

### Phase 0 — Decisions locked (this doc)

- [x] Identity = `facade/src/identity_hash.h` (`name=sha256(exe)[0:4]hex`) — C header is canonical
- [x] Three REGISTER modes, tagged (heuristic fallback temporarily)
- [x] Import into `~/.facade/apps/{identity}/blueprints/`
- [x] Precedence: pin > cache > external > text > error
- [x] DB: path + checksum + `source` (no blob in v1)
- [x] Config `blueprint_import = always|never|ask` (v1 implements always/never)

### Phase 1 — Identity + resolve (core)

1. Implement `bp_compute_identity(name, pid)` to match **`facade/src/identity_hash.h`**
   exactly (resolved path + SHA-256, 8 hex chars).
2. HELLO: set `app_identity` from that; log exe path.
3. Fix `bp_resolve` order to match precedence (text currently wins first —
   demote text after pin/cache).
4. Unit tests: identity **equals** `tools/facade-identity` output for same path;
   resolve pipeline order.

### Phase 2 — REGISTER modes + import

1. Wire: mode-tagged REGISTER (or documented heuristic + bind helpers).
2. Path: resolve relative to exe dir; import per policy.
3. Text: import per policy; else session-only.
4. `source` column migration in `schema_blueprints`.
5. Config `blueprint_import`.
6. Integration: fresh FACADE_HOME, run countdown with only package `.face`
   path → window works; second run uses cache without package path.

### Phase 3 — Install UX

1. setup.sh / update.sh: seed known apps into identity dirs.
2. Optional `facade-import-blueprint` CLI.
3. groucho: show identity dirs, source, re-import button.

### Phase 4 — `ask` consent (**deferred past v1**)

**Deferred:** groucho “cache this blueprint?” page (and any face modal) is
**not** in v1 — see “Asking the user” above. v1 ships `always`/`never` only.

When Phase 4 is scheduled:

1. Groucho pending-imports page (primary) and/or face prompt protocol.
2. Persist consent per `(identity, bp_name)`.

### Phase 5 — Docs

1. Rewrite stale claims in `doc/ai_intro.md`, `blueprint_versioning.md`
   status section, `blueprint/plan.md` to match code after Phase 1–2.

---

## Open questions (non-blocking for Phase 1–2)

1. **`ask` UX (deferred):** groucho consent page vs face modal — Phase 4 only;
   **v1 has no groucho cache-consent page** (decision above). Does not block
   `always`/`never`.
2. **Version filenames on import:** preserve source basename vs force
   `{bp_name}={sha8}.face` for uniqueness. Proposal: preserve basename if it
   matches `{bp_name}=*.face` or `{bp_name}.face`, else `{bp_name}={sha8}.face`.
3. **logic_registrations key:** bare name vs identity — needed when two
   countdowns want different default faces; later.
4. **Blob in DB:** defer unless a concrete need (export, atomicity) appears.

---

## Summary recommendation

| Question | Answer |
|----------|--------|
| Must apps pre-install into `~/.facade/`? | **No** — path or text on first run is enough if import policy copies them |
| Can app send a path? | **Yes** — relative to exe dir preferred; broker copies, never executes |
| Can app send text? | **Yes, discouraged** — same import policy |
| Does broker hold blueprints? | **Yes** — as files under identity + DB rows (path, checksum, source); blobs optional later |
| Unique names? | **Yes** — `identity_hash.h`: `name=sha256(exe_path)[0:4]hex` from SO_PEERCRED |
| Ask user before cache? | **Config `blueprint_import`**; **v1 = `always`/`never` only** — groucho consent page **deferred** to Phase 4 |

This is one process: **tagged REGISTER → resolve (pin/cache/external/text) →
optional import into hashed identity dir → parse → spawn face.**
