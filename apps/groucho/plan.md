# groucho — Masque Admin App

## What is this?

groucho is a masque app that manages the system. It connects as admin,
registers its own blueprint, and uses the rendered UI to let users manage
facades, blueprints, logic registrations, preferences, and translations.
Whatever facade the user prefers renders groucho's UI — it's just another
masque app.

## Architecture

```
groucho ──BIND──▶ masqued ──admin/──▶ store (DB)
                    │
                    ├── CMD_* (writes): groucho sends, admin/ enforces
                    ├── STATE_* (reads): groucho queries, gets lists
                    └── signal/var: facade ↔ groucho (via handoff)
```

groucho doesn't own any UI. It defines a blueprint. The facade renders it.
groucho handles signals from the facade and translates them to admin commands.

## Setup wizard

groucho guides first-time users through setup on the **Setup tab**:

1. **Scan** — discovers facades in `~/bin/` (veneer, rapture, waxeye), registers them
2. **Set Default** — picks the default facade from the populated ComboBox
3. **Language & Font** — sets language, fallback chain, font path, font size
4. **Register app (optional)** — binds an app's blueprint to a facade

The description StatusBar at the bottom shows context for what to do next.

## Tab layout (v0.4)

| Tab | Purpose |
|-----|---------|
| Setup | First-time wizard: scan facades, set defaults, register apps |
| Facades | List/add/remove facades, set default |
| Apps | Blueprints + logic registrations (app → blueprint → facade) |
| Translations | View/add translation entries, language management |
| Fonts | Browse, preview, assign fonts to 9 standard Font Types |

Plus: description StatusBar (context help) + status StatusBar (feedback).

## Signal flow

1. groucho starts, connects as admin (`is_admin=1`)
2. Registers blueprint, waits for tree (via veneer or preferred facade)
3. surface_id obtained → sends STATE_BLUEPRINTS, STATE_FACADES, STATE_LOGICS, STATE_LANGUAGES, STATE_TRANSLATIONS
4. on_state callback fires → extracts data → sends var updates to populate ComboBoxes
5. User interacts → signal fires → groucho handler sends CMD_* command
6. on_ack callback fires → updates status bar → re-queries state to refresh UI

## Files

```
apps/groucho/
├── plan.md
├── main.c                      # Entry: connect, register, poll, handle signals
├── Makefile
└── groucho-admin-v0.1.blueprint # UI layout (loaded at runtime)
```

Single .c file. groucho is a thin signal↔command bridge.
Blueprint lives in a separate file so it can be edited without recompiling.

## Build

```makefile
LDFLAGS += -L../../masque/lib -lmasque-bind -L../../masque/src/com -lipc \
           -L$(NNG_DIR)/build -lnng -lpthread
```

Same as any masque app. Links libmasque-bind.so from masque/lib/.
Built by `tools/update.sh` (added to build chain).

## Entry in config

```ini
[prefs]
admin = groucho
```

masqued only allows admin commands from apps listed here.

## Wire protocol

| MSG type | Purpose | Response |
|----------|---------|----------|
| MSG_STATE_BLUEPRINTS (70) | Query blueprints | List of (logic, name, path) |
| MSG_STATE_FACADES (71) | Query facades | List of (id, path, name, is_default) |
| MSG_STATE_LOGICS (72) | Query logic registrations | List of (logic, bp, facade, auto_launch) |
| MSG_STATE_LANGUAGES (76) | Query distinct languages | List of language codes |
| MSG_STATE_TRANSLATIONS (77) | Query translations | List of (src_lang, dst_lang, src, dst) |

## Backend gaps (known)

- `store_pref_get/set` now generic key-value (user_prefs schema migrated)
- `store_translation_foreach` exists but no per-language filtering
- No per-app override table yet (deferred)
- Label widget has no `name` property — description area uses StatusBar
- No `onhover` property — description bar not hover-wired yet

## Status

v0.3:
- ✅ 4-tab blueprint: Setup, Facades, Apps, Translations
- ✅ Setup wizard: scan facades, set defaults, register apps
- ✅ fac_scan: discovers veneer/rapture/waxeye in ~/bin/
- ✅ STATE_LANGUAGES + STATE_TRANSLATIONS wired
- ✅ All ComboBoxes populated via var updates
- ✅ Generic key-value prefs (font, font_size, language, fallback)
- ✅ Description + status StatusBars
- ✅ Built by tools/update.sh
- ✅ Blueprint versioning: pin blueprints to specific files
- ✅ Per-app facade mapping via logic_registrations

v0.4 (planned):
- [ ] Fonts tab: browse, preview, assign fonts to 9 Font Types
- [ ] Font scanning: fontconfig + user directories
- [ ] Preview rendering: ImageMagick "AaBbCc.." to PNG
- [ ] Font directory management: add/remove dirs
- [ ] DB schema: font_types table

Hot reload (done):
- [x] Switch Facade button on Facades tab — sends CMD_SWITCH_FACADE to masqued
- [x] Uses `fac_list` ComboBox selection as target facade
