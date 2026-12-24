# User/Broker Control Serendipities

> Extracted from `apps/groucho/plan.md`, `facade/src/broker/admin/plan.md`,
> `facade/src/broker/store/plan.md`, `doc/ai_i18n.md`

The admin interface is the wire protocol. groucho is just one admin app.
Third parties can write their own. The broker doesn't care who's talking —
it checks `is_admin`, dispatches CMD_*/STATE_*, responds with ACK/lists.

## The admin API is the wire protocol

No separate admin protocol. No separate admin connection. No separate
admin library. The admin API IS the wire protocol — CMD_* and STATE_*
message types on the BIND socket.

```
Admin app → CMD_ADD_BLUEPRINT(logic, name, path) → facaded
facaded → CMD_STATE_ACK(ok=1, "ok") → Admin app

Admin app → CMD_STATE_FACES() → facaded
facaded → CMD_STATE_FACES(count, [{id, path, name, is_default}...]) → Admin app
```

Same socket. Same wire format. Same message framing. The only difference
is the command range (0x44–0x58 for admin CMD_*, 0x61–0x6B for STATE_*).

This means:
- **Any app can be an admin** — connect as `is_admin=1`, send CMD_*
- **No special tooling** — use the same bind library as any app
- **Works over any transport** — UDS, QUIC, SSH, WebSocket
- **Scriptable** — write a C program that sends admin commands
- **Language-agnostic** — Python, Go, Rust bindings work the same

## groucho is just an app

groucho is a facade app. It connects to facaded, registers a blueprint,
receives a widget tree, renders via a face. It's not special. It's
not a system tool. It's not a binary that talks to the database directly.

```
groucho ──BIND──▶ facaded ──admin/──▶ store (DB)
                    │
                    ├── CMD_* (writes)
                    ├── STATE_* (reads)
                    └── signal/var (face ↔ groucho)
```

groucho translates user interactions into admin commands. Button click →
CMD_ADD_BLUEPRINT. ComboBox selection → STATE_FACES. That's it.

This means:
- **groucho can be replaced** — write your own admin app, same API
- **groucho can be extended** — add tabs, add commands, add widgets
- **groucho renders on any face** — veneer, flintlock, dandy, whatever
- **groucho is just 500 lines** — thin signal↔command bridge

## Third-party admin apps are expected

The admin API is public. Any app that connects with `is_admin=1` can
send CMD_* and STATE_* messages. groucho is the reference implementation.
Third parties are expected to build:

| Admin app | Purpose |
|-----------|---------|
| groucho | General-purpose admin UI (tabs, combo boxes, buttons) |
| fonzie | Font management (browse, preview, assign font types) |
| visage | User-facing admin surface |
| CLI tool | Scripted admin (command-line, CI/CD, automation) |
| Web dashboard | Browser-based admin (via WebSocket face) |
| Mobile admin | Phone-based admin (via QUIC) |

(polyglot is i18n management too — but as a CLI that opens the DB
directly, bypassing facaded entirely. It's the exception, not the pattern.)

Each admin app is a facade app with its own blueprint, its own face,
its own UI. The broker doesn't care. It just checks `is_admin` and
dispatches.

## The admin gate is in config, not the DB

```ini
[prefs]
admin = groucho, fonzie, visage
```

The admin allowlist is ONLY in `.facade/config`. Never in the DB. This
is intentional — if it were in the DB, a buggy admin app could lock
itself out or grant itself permissions.

Config is the root of trust. The DB is operational state. Config says
WHO can admin. The DB stores WHAT they admin.

This means:
- **Config can't be changed via CMD_*** — only by editing the file
- **DB can be changed via CMD_*** — blueprints, faces, prefs, translations
- **No privilege escalation** — compromised DB can't grant admin access
- **Recovery is simple** — edit config, restart facaded

## Every CMD_* gets an ACK

Every write command gets a response:

```
Admin → CMD_ADD_BLUEPRINT(...)
facaded → CMD_STATE_ACK(ok=1, "ok")
  or
facaded → CMD_STATE_ACK(ok=0, "failed to add blueprint")
```

The ACK tells the admin app if the command succeeded. No silent failures.
No fire-and-forget. Every mutation is acknowledged.

This means:
- **UI feedback** — groucho shows "OK: blueprint added" or "FAIL: ..."
- **Scriptability** — CLI tool checks return code
- **Debugging** — log the ACK, see what happened
- **Idempotency** — retry on failure, same result

## STATE_* responses map to ComboBoxes

Every STATE_* response delivers a list. The admin app renders these as
combo boxes:

```
STATE_FACES response → ["veneer", "flintlock", "dandy"]
  → groucho sends var("fac_select", "veneer,flintlock,dandy")
  → face renders ComboBox with those options
```

The bind library doesn't need special combo code. The face already has
WIDGET_COMBOBOX with PROP_OPTIONS as a comma-separated string. The admin
app just sends a var update with the options list.

This means:
- **No custom widget protocol** — standard ComboBox widget
- **Dynamic lists** — query DB, update ComboBox, no blueprint change
- **Selection feedback** — face sends signal when user selects
- **Works with any face** — veneer, flintlock, dandy all have ComboBox

## The admin app doesn't know about the DB

groucho sends CMD_ADD_BLUEPRINT. It doesn't know about SQLite, prepared
statements, INSERT OR REPLACE, or schema migrations. The admin layer
handles all of that.

```
groucho: CMD_ADD_BLUEPRINT("myapp", "main", "/path/to/main.face")
admin/:  → store_blueprint_add(store, "myapp", "main", "/path/to/main.face")
store/:  → INSERT OR REPLACE INTO blueprints ...
```

The admin app is a UI. The admin layer is policy. The store is persistence.
Three layers, three concerns.

This means:
- **Admin apps are simple** — send commands, display results
- **Store changes don't break admin apps** — API stays the same
- **Multiple admin apps share the store** — same DB, same data
- **Testing is easy** — mock the store, test the admin layer

## The domain modules own their schemas

Each store module owns its tables:

| Module | Tables |
|--------|--------|
| blueprint.c | blueprints |
| face.c | faces, logic_registrations, user_prefs, style_prefs, surfaces, broker_config, recent_apps |
| i18n.c | i18n, translations, i18n_resolved (VIEW) |
| cache.c | cache_entries |
| font.c | font_types |

Adding a new table = one new .c file. The module exports `schema_*()` called
by `store_open()`. Migrations live next to the code that uses them.

This means:
- **No central schema file** — each module owns its tables
- **No migration framework** — `CREATE TABLE IF NOT EXISTS` + `INSERT OR REPLACE`
- **Easy to extend** — add a .c file, register in store_open()
- **Easy to test** — each module testable in isolation

## CMD_* and STATE_* cover everything

| Domain | Write (CMD_*) | Read (STATE_*) |
|--------|--------------|----------------|
| Blueprints | ADD, REMOVE, SAVE | BLUEPRINTS |
| Faces | ADD, REMOVE, SET_DEFAULT | FACES |
| Logic | REGISTER, REMOVE | LOGICS |
| Preferences | SET_PREF | PREFS |
| Translations | ADD_TRANSLATION, SET_LANGUAGE | LANGUAGES, TRANSLATIONS |
| Fonts | SET_FONT | FONTS |
| Cache | CLEAR_CACHE | — |
| i18n | IMPORT_I18N | — |
| Hot reload | SWITCH_FACE | — |
| Config | — | REFRESH (re-read config) |

Every domain has write commands and read queries. The admin app uses
these to manage the system. No direct DB access. No file manipulation.
No shell commands.

This means:
- **Complete API** — everything the admin needs is in the protocol
- **Consistent pattern** — CMD_* writes, STATE_* reads, ACK confirms
- **No hidden operations** — everything goes through the protocol
- **Auditable** — log every CMD_*, see every change

## The admin layer is policy, not just access control

The admin layer doesn't just check `is_admin`. It enforces policy:

- **Default face** — SET_DEFAULT clears all others, sets one (transaction)
- **Logic registration** — binds app → blueprint → face
- **Translation scoping** — per-app, per-user, override levels
- **Font assignment** — 9 font types, global defaults, per-face overrides
- **Cache invalidation** — CLEAR_CACHE for specific app or all apps

The admin layer is the broker's brain. Config bootstraps it. The DB
stores it. The admin app manages it.

## The admin protocol is the contract

Everything above the admin protocol (admin apps, UIs, scripts) is user
code. Everything below (store, DB, file I/O) is infrastructure.

The admin protocol is the single point of agreement. groucho uses it.
fonzie uses it. polyglot uses it. CLI tools use it. Web dashboards use
it. All send CMD_*, all read STATE_*, all get ACKs.

If a CMD_* or STATE_* is in wire.h, it's available. If it's not, it
doesn't exist. No hidden commands, no undocumented operations, no
implementation-specific behavior. The protocol is the truth.

## Adding a new admin command

1. Define opcode in `wire.h` (next in CMD_* or STATE_* range)
2. Add handler in `admin_cmd.c` or `admin_state.c`
3. Add `case` to `admin_handle()` dispatch
4. Add wrapper in `bind_admin.c` with FACADE_API
5. Add declaration in `bind.h`
6. Use in admin app

No parser changes. No store changes (unless adding a table). No face
changes. The admin layer is self-contained.

## The admin app pattern

Every admin app follows the same pattern:

```c
int main(void) {
    facade_bind_t *b = facade_bind_connect(uri);
    facade_bind_hello(b, "my_admin_app", 1);  // is_admin=1
    facade_bind_register(b, "my_admin_blueprint");
    facade_bind_on_ack(b, on_ack, NULL);
    facade_bind_on_state(b, on_state, NULL);
    facade_bind_on_signal(b, "button_click", on_signal, NULL);
    // ... register more signals ...

    while (facade_bind_poll(b, 100) >= 0) {}
    facade_bind_disconnect(b);
}
```

Connect as admin. Register blueprint. Handle signals. Send CMD_* on
button clicks. Display STATE_* results in ComboBoxes. Show ACK in
status bar.

That's the entire pattern. Every admin app is this, plus more signals
and more commands.

## The face doesn't know it's admin

The face renders the admin UI the same way it renders any UI. It
doesn't know the app is sending CMD_* commands. It doesn't know the
ComboBox is populated from a DB query. It just renders widgets and
forwards signals.

This means:
- **Admin UI is just a UI** — same widgets, same properties, same rendering
- **Any face works** — veneer for GTK, flintlock for FLTK, dandy for browser
- **No admin-specific rendering** — no special colors, no special widgets
- **The user sees a normal app** — not a system tool, not a config file editor

## The user controls the broker through the UI

The user opens groucho. They see tabs: Setup, Faces, Apps, Translations,
Fonts. They click buttons, select from combo boxes, type in entries. Each
action sends a CMD_* command. The broker processes it. The UI updates.

The user never sees:
- The wire protocol
- The database
- The config file
- The filesystem
- The command line

The user sees a UI. The UI controls the broker. The broker manages the
system. The user is in control.

This is the same insight as the face serendipities. The server provides
structure. The face provides interpretation. The user controls the
presentation. The admin app is just another app with a different blueprint.
