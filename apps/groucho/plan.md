# groucho — Facade Admin App

## What is this?

groucho is a facade app that manages the system. It connects as admin,
registers its own blueprint, and uses the rendered UI to let users manage
faces, blueprints, logic registrations, preferences, and translations.
Whatever face the user prefers renders groucho's UI — it's just another
facade app.

## Architecture

```
groucho ──BIND──▶ facaded ──admin/──▶ store (DB)
                    │
                    ├── CMD_* (writes): groucho sends, admin/ enforces
                    ├── STATE_* (reads): groucho queries, gets lists
                    └── signal/var: face ↔ groucho (via handoff)
```

groucho doesn't own any UI. It defines a blueprint. The face renders it.
groucho handles signals from the face and translates them to admin commands.

## Setup wizard

groucho guides first-time users through setup on the **Setup tab**:

1. **Scan** — discovers faces in `~/bin/` (veneer, flintlock, dandy, trinket, pewter), registers them
2. **Set Default** — picks the default face from the populated ComboBox
3. **Language & Font** — sets language, fallback chain, font path, font size
4. **Register app (optional)** — binds an app's blueprint to a face

The description StatusBar at the bottom shows context for what to do next.

## ComboBox picks (veneer contract)

Options var and `onchange` slot are **different names**. Veneer sends the
selected **index as a decimal string** on `onchange`; resolve against the
parallel array built when STATE_* pushes options (see
`facade/doc/writing_apps.md` → ComboBox Selection).

| Options var | Pick signal | Resolves to |
|-------------|-------------|-------------|
| `fac_list` | `fac_pick` | `g_fac_selected` (Faces + App Config stylesheet) |
| `pref_fac_list` | `pref_fac_pick` | `g_pref_fac_selected` (Language tab only) |
| `logic_select` | `logic_pick` | `g_logic_selected` |
| `bp_select` | `bp_pick` | `g_bp_selected` (`identity/name`) + @key scan |
| `i18n_lang_select` | `lang_pick` | `g_i18n_lang` |
| `i18n_app_select` | `app_pick` | `g_i18n_app_select` + sources label |
| `trans_list` | `trans_pick` | display selection (reserved) |
| `sess_select` | `sess_pick` | `g_sess_selected` + `sess_info` label |
| `font_type_select` | `font_type_pick` | `g_font_type_selected` + path/current labels |

## Tab layout (groucho-0.2.4 / title v0.3)

| Tab | Purpose |
|-----|---------|
| Faces | List/add/remove faces (id + display name + path), set default, hot-reload |
| Language | **Own face scope** (`pref_fac_list`) — language/fallback/font prefs |
| Fonts | Global `font_types` view/assign/reload (`STATE_FONTS` / `CMD_SET_FONT`); Fonzie for browse/preview |
| Network | Policy admin (`STATE_NETWORK` / `CMD_SET_NETWORK`): listen, peers, share + PSK hint; share hot, listen/peers restart |
| Apps | Live **sessions** (STATE_SESSIONS) + logic registrations + blueprints |
| App Config | Per-app identity: language, font, stylesheet, i18n sources, reimport |
| Translations | View/add translation entries |

Plus: status StatusBar (feedback).

## App Config (i18n Phase 5)

- App identity ComboBox populated from STATE_BLUEPRINTS identities
- Load Prefs → STATE_PREFS seeds language/fallback/font/font_size entries
- Apply Language / Apply Font → `set_pref(identity, key, val)`
- Apply Stylesheet → `CMD_SET_STYLE` (0x57) → style_prefs + immediate
  `CMD_CONFIG` hot-reload to live matching surfaces (no Reload Blueprint)
- i18n sources label: global pack, app pack, my_very_own paths
- Blueprint i18n keys: client-side `@key` scan of selected .face
- Reimport → DB / Clear Cache / Reload Blueprint buttons

`bp_pref_get` resolves DB prefs by app_identity first, then face_id —
matches identity-keyed `CMD_IMPORT_I18N` language read.

## Signal flow

1. groucho starts, connects as admin (`is_admin=1`)
2. Registers blueprint, waits for tree (via veneer or preferred face)
3. surface_id obtained → sends STATE_BLUEPRINTS, STATE_FACES, STATE_LOGICS, STATE_LANGUAGES, STATE_TRANSLATIONS
4. on_state callback fires → extracts data → sends var updates to populate ComboBoxes
5. User interacts → signal fires → groucho handler sends CMD_* command
6. on_ack callback fires → updates status bar → re-queries state to refresh UI

## Files

```
apps/groucho/
├── plan.md
├── main.c                      # Entry: connect, register, poll, handle signals
├── Makefile
└── groucho-0.2.4.face          # UI layout (loaded at runtime; main.c hardcodes name)
```

Single .c file. groucho is a thin signal↔command bridge.
Blueprint lives in a separate file so it can be edited without recompiling.
Older `groucho-admin-v0.1.face` kept for reference (not loaded).

## Build

```makefile
LDFLAGS += -L../../facade/lib -lfacade-bind -L../../facade/src/com -lipc \
           -L$(NNG_DIR)/build -lnng -lpthread
```

Same as any facade app. Links libfacade-bind.so from facade/lib/.
Built by `tools/update.sh` (added to build chain).

## Entry in config

```ini
[prefs]
admin = groucho
```

facaded only allows admin commands from apps listed here.

## Wire protocol

| MSG type | Purpose | Response |
|----------|---------|----------|
| CMD_STATE_BLUEPRINTS (0x62) | Query blueprints | List of (identity, name, path) |
| CMD_STATE_FACES (0x63) | Query faces | List of (id, path, name, is_default) |
| CMD_STATE_LOGICS (0x64) | Query logic registrations | List of (logic, bp, face, auto_launch) |
| CMD_STATE_PREFS (0x65) | Query prefs for face/identity | List of (key, value) |
| CMD_STATE_LANGUAGES (0x67) | Query distinct languages | List of language codes |
| CMD_STATE_TRANSLATIONS (0x68) | Query translations | List of (src_lang, dst_lang, src, dst) |
| CMD_SET_STYLE (0x57) | Bind stylesheet to face+app | ACK |
| CMD_SET_I18N (0x58) | Personal i18n override (level 3); empty value = clear | ACK + surface re-emit |
| CMD_SET_NETWORK (0x5B) | `net.share`/`net.peers`/`net.quic_listen`; empty = clear | ACK (share hot; listen/peers restart) |
| CMD_STATE_NETWORK (0x6E) | Effective net.* + hot/source + `net.psk_set` hint | key/value rows |
| CMD_IMPORT_I18N (0x50) | Reimport i18n for identity | ACK |
| CMD_CLEAR_CACHE (0x4F) | Clear cache for identity | ACK |
| CMD_SET_PREF (0x4A) | Set face/identity key-value | ACK |

## Backend gaps (known)

- `store_pref_get/set` now generic key-value (user_prefs schema migrated)
- `store_translation_foreach` exists but no per-language filtering
- ✅ Layer 4: per-app/global i18n overrides via CMD_SET_I18N (Translations tab Set/Clear)
- Label widget has no `name` property — description area uses StatusBar
- No `onhover` property — description bar not hover-wired yet
- No STATE for style_prefs — stylesheet path not loaded back into UI
- No STATE for listing i18n source files — paths shown as static labels

## Status

v0.3 hygiene + layout (current):
- ✅ Title/main version unified to **v0.3** (filename stays `groucho-0.2.4.face` for pins)
- ✅ Language tab own face scope: `pref_fac_list` / `pref_fac_pick` (no cross-tab leak)
- ✅ Apps tab live sessions via `CMD_STATE_SESSIONS` (0x6A) + `sess_info` label
- ✅ Apps tab labels: Running sessions vs Logic registrations (was mislabeled)
- ✅ Faces register: display-name Entry; `fac_add` defaults name → id
- ✅ Stylesheet tooltip `.mkv` → `.css / .qss`
- ✅ Language entries have Var binds; push_settings seeds pref_* on seat
- ✅ Dropped dead pushes/regs: `fac_select`, `i18n_lang_select2`, `pref_apply`
- ✅ ComboBox onchange picks: index → parallel array (fac/pref_fac/logic/bp/lang/app/trans/sess/font)
- ✅ test_harness installs groucho blueprints into isolated home
- ✅ Fonts tab: summary + type combo + path Entry; Apply → `CMD_SET_FONT`, Reload → `STATE_FONTS`
- ✅ Network tab (after Fonts): listen/peers/share Entries + PSK set/unset hint; Apply sends only dirty keys; empty = clear; share hot, listen/peers "restart facaded"

Earlier v0.3:
- ✅ 4-tab blueprint: Setup, Faces, Apps, Translations
- ✅ Setup wizard: scan faces, set defaults, register apps
- ✅ fac_scan: discovers veneer/flintlock/dandy/trinket/pewter in ~/bin/
- ✅ STATE_LANGUAGES + STATE_TRANSLATIONS wired
- ✅ All ComboBoxes populated via var updates
- ✅ Generic key-value prefs (font, font_size, language, fallback)
- ✅ Description + status StatusBars
- ✅ Built by tools/update.sh
- ✅ Blueprint versioning: pin blueprints to specific files
- ✅ Per-app face mapping via logic_registrations

v0.2.4 + i18n Phase 5:
- ✅ App Config tab: per-app language/font/stylesheet by identity
- ✅ CMD_SET_STYLE 0x57 → store_style_set
- ✅ bp_pref_get identity-first DB lookup (import/apply agree)
- ✅ STATE_PREFS seeds App Config entries
- ✅ i18n source path labels + Reimport/Clear Cache/Reload buttons
- ✅ Blueprint @key scan display (client-side .face read)

v0.4 (planned):
- [x] Network tab: view quic_listen/peers/share; edit share (hot) — also listen/peers (cold, restart hint)
- [ ] Font scanning / preview — stays in **fonzie** (specialist)
- [ ] Font directory management — stays in **fonzie**

Hot reload (done):
- [x] Switch Face button on Faces tab — sends CMD_SWITCH_FACE to facaded
- [x] Uses `fac_list` ComboBox selection as target face
