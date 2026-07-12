# Next — Tasklist

> Generated 2026-07-12 from session work

## Done (this session)

### Blueprint versioning and resolution
- [x] `blueprint/` module: `bp_resolve()`, `bp_compute_identity()`, `bp_app_facade()`
- [x] `ipc_server_get_peer_pid()` via NNG `NNG_OPT_PEER_PID`
- [x] Session `app_identity` field, computed at HELLO from `/proc/{pid}/exe`
- [x] Identity: FNV-1a hash, 5 hex chars (`name=hash[0:5]`)
- [x] Per-app facade selection via `logic_registrations` (was unused, now wired)
- [x] `spawn.c`: `resolve_face_path()` uses session's facade, not hardcoded default
- [x] FACE reuse fix: `resolve_and_send_surface()` helper, second app gets surface
- [x] Filesystem fallback: `~/.masque/apps/{identity}/blueprints/{name}=*.masque`

### Per-app config
- [x] `bp_read_app_config()`: reads `apps/{identity}/config` `[prefs]` section
- [x] `bp_pref_get()`: resolution per-app config → DB user_prefs → NULL
- [x] session.c language lookup uses `bp_pref_get()`

### i18n pipeline
- [x] i18n table: `app_identity` + `override_level` columns (with migration)
- [x] `i18n_resolved` VIEW: picks highest override_level per scope
- [x] `store_i18n_add_scoped()`, `store_i18n_get_scoped()`
- [x] `store_i18n_import_file()`: parses `.i18n` `[lang]` sections
- [x] `i18n_set_app_identity()`: scopes lookups to app identity

### Style architecture
- [x] `style_prefs` table: `(facade_id, app_identity) → stylesheet_path`
- [x] `masque_face_set_style_dialects()`: facade announces dialect priorities
- [x] FACE_HELLO includes dialect priorities
- [x] `bp_resolve_stylesheet()`: DB lookup, dialect matching, fallback
- [x] `store_style_set/get/remove()` functions

### Directory restructure
- [x] `blueprints/` → `apps/{identity}/blueprints/`
- [x] Config default: `$MASQUE_HOME/apps`
- [x] Updated all docs, tests, setup.sh

### Documentation
- [x] `blueprint_versioning.md` — moved to doc/, identity scheme marked REQUIRED
- [x] `app_hash.md` — per-app identity directory spec
- [x] `ai_intro.md` — blueprint module, identity gotcha, updated key processes
- [x] `masqued.md` — blueprint module in files listing, session lifecycle note

### Tools
- [x] `tools/identity.sh` — compute identity from path

---

## Remaining: blueprint_versioning.md

### Checksum verification
- [x] Compute SHA256 of blueprint file at resolution time
- [x] Store checksum in `blueprints` table
- [x] Verify on resolution, re-read if mismatch

### DB migration
- [x] Migrate old `logic_name`-based DB entries to `app_identity`-based
- [x] Remove inline text as primary registration path (keep as fallback)

---

## Remaining: app_hash.md

### i18n: file import pipeline
- [ ] `.i18nz` extractor (unzip to temp, import each `.i18n`)
- [ ] `~/.masque/i18n/my_very_own.i18n` personal override import
- [ ] `apps/{identity}/i18n/my_very_own.i18n` app-specific personal import
- [ ] Groucho UI: "Reimport → DB" button for each i18n source

### Styles: hot reload
- [ ] Read stylesheet file on change (mtime check or inotify)
- [ ] Send `MSG_CONFIG` (opcode 35) to face when stylesheet updates
- [ ] Groucho UI: stylesheet picker (assign file to facade+app)

### Cache
- [x] Define cache invalidation rules (checksum-based: SHA256 of source)
- [x] Add `apps/{identity}/cache/` directory management
- [x] Cache clear command in groucho (MSG_CMD_CLEAR_CACHE, opcode 61)

### Groucho: App Config tab
- [ ] Show per-app config (font, language, fallback)
- [ ] Edit per-app config
- [ ] Show i18n sources (app.i18n, my_very_own.i18n)
- [ ] Reimport i18n button
- [ ] Show assigned stylesheet
- [ ] Clear cache button

### Cleanup
- [ ] Uninstall button in groucho (removes identity directory)
- [ ] Orphan detection (directories with no matching DB entries)

---

## Future considerations

- [ ] Multi-client test (two apps sharing one FACE)
- [ ] Broadcast test (var updates to multiple surfaces)
- [ ] Disconnect/cleanup tests
- [ ] Perl XS bindings for bind/face
- [ ] SHA256 if FNV-1a collisions become a concern
- [ ] Session slot reuse (currently unbounded array growth)
