# admin/ — Policy Layer

## What is this?

admin/ is masqued's policy layer. Config (`masque/src/config/`) is just
initial user-defined defaults to bootstrap masqued on first run. Once
running, the DB and admin/ have the final operational say on everything.

The one exception: the admin allowlist lives ONLY in `.masque/config`.
This is intentional — if it were in the DB, a buggy admin app could lock
itself out or grant itself permissions. Config is the root of trust.

groucho manages user preferences: apps, facades, stylesheets. Users will
have many different combinations. The UI must make this easy and fun.

## Responsibilities

- **Access control**: is this session allowed to do what it's asking?
- **CMD_* writes**: add/remove blueprints, facades, logics, prefs, translations
- **STATE_* reads**: query the DB, return lists to admin apps
- **Policy enforcement**: defaults, auto-launch, translation resolution

## Key principle: lists map to ComboBox/DropDown

Every STATE_* response delivers a list of items. The admin app (groucho)
renders these as combo boxes / drop-down lists in the facade. This means:

- STATE_BLUEPRINTS → ComboBox of `[logic/name]`
- STATE_FACADES → ComboBox of `[facade name]`
- STATE_LOGICS → ComboBox of `[logic name]`
- STATE_PREFS → Key/value pairs for a selected facade

The bind library does NOT need special combo code. The facade (veneer,
rapture, etc.) already has WIDGET_COMBOBOX (opcode 21) with PROP_OPTIONS
as a comma-separated string. The app sends a var update with the options
list, and the facade renders it.

Flow:
```
groucho sends STATE_BLUEPRINTS → admin/ queries store →
admin/ responds with list → groucho sends var "blueprint_options"
with comma-separated names → veneer updates the ComboBox
```

## Architecture

```
groucho ──BIND──▶ masqued ──admin/──▶ store (DB)
                    │
                    ├── CMD_* (writes): DB mutations
                    └── STATE_* (reads): query DB, respond with lists
```

Config bootstraps. DB rules. admin/ enforces policy. groucho presents UI.

## Protocol

### Write commands (CMD_*)

Client sends CMD_* on BIND socket. Masqued responds with MSG_CMD_ACK.

| MSG | Payload | ACK |
|-----|---------|-----|
| MSG_CMD_ADD_BLUEPRINT (50) | `[logic][name][path]` | `[ok:1][msg]` |
| MSG_CMD_REMOVE_BLUEPRINT (51) | `[logic][name]` | `[ok:1][msg]` |
| MSG_CMD_SAVE_BLUEPRINT (52) | `[logic][name][text]` | `[ok:1][msg]` |
| MSG_CMD_ADD_FACADE (53) | `[id][path][name]` | `[ok:1][msg]` |
| MSG_CMD_REMOVE_FACADE (54) | `[id]` | `[ok:1][msg]` |
| MSG_CMD_SET_DEFAULT_FACADE (55) | `[id]` | `[ok:1][msg]` |
| MSG_CMD_SET_PREF (56) | `[facade][key][value]` | `[ok:1][msg]` |
| MSG_CMD_REGISTER_LOGIC (57) | `[logic][bp][facade][auto:1]` | `[ok:1][msg]` |
| MSG_CMD_REMOVE_LOGIC (58) | `[logic]` | `[ok:1][msg]` |
| MSG_CMD_ADD_TRANSLATION (59) | `[src_lang][dst_lang][src][dst]` | `[ok:1][msg]` |
| MSG_CMD_SET_LANGUAGE (60) | `[facade][lang]` | `[ok:1][msg]` |

### Read queries (STATE_*)

Client sends STATE_* on BIND socket. Masqued responds with same msg_type.

| MSG | Request | Response |
|-----|---------|----------|
| MSG_STATE_BLUEPRINTS (70) | empty | `[count:2][{logic}{name}{path}]...` |
| MSG_STATE_FACADES (71) | empty | `[count:2][{id}{path}{name}{is_default:1}]...` |
| MSG_STATE_LOGICS (72) | empty | `[count:2][{logic}{bp}{facade}{auto:1}]...` |
| MSG_STATE_PREFS (73) | `[facade]` | `[count:2][{key}{value}]...` |
| MSG_STATE_REFRESH (75) | empty | re-read config, ACK |

All string fields use `[len:2][data]` encoding. Count is uint16 LE.

## Files

```
admin/
├── plan.md           # This file
├── admin.h           # Entry point: admin_handle()
├── admin_cmd.c       # CMD_* handlers (moved from admin.c, no logic changes)
├── admin_state.c     # STATE_* handlers (new)
```

## Open questions

### 1. Admin gate dispatch

**Best option**: masqued.c passes all messages in range to `admin_handle()`.
admin/ is self-contained — it checks is_admin, dispatches, responds.
masqued.c stays thin.

### 2. config_admin_allowed

Stays in config.c. admin/ calls it. Config owns the data, admin/ owns the
decision to enforce it. The allowlist is ONLY in `.masque/config` — never
in the DB. This prevents a compromised DB from escalating privileges.

### 3. STATE_* response format

**Best option**: Reuse wire string encoding `[len:2][data]`. Consistent with
the rest of the protocol. No new serialization format. The admin app
unpacks strings and feeds them to ComboBox widgets as comma-separated
options via var updates.

### 4. STATE_* response size

**Best option**: Single response, no pagination. MNG caps at 1MB. Even 1000
blueprints at ~100 bytes each is 100KB. Pagination is unnecessary for v0.1.

### 5. STATE_* synchronicity

**Best option**: Fire-and-drain. Client sends query, the response arrives
as a message on the next `masque_bind_drain()` / poll cycle. The IPC is
nonblocking NNG PAIR1 — consumer polls an event fd, reads events from a
self-pipe. No blocking, no threads waiting. The bind library needs a
callback (e.g. `on_state_blueprints`) that fires when the response
arrives, same pattern as `on_signal` / `on_var`.

### 6. Error handling

**Best option**: Empty list (count=0) on store failure. Client sees zero
items and can display an error. Never silently drop — the client always
gets a response.

### 7. MSG_STATE_REFRESH (75)

**Best option**: Re-read config from disk, ACK with ok=1. This lets groucho
trigger a config reload if it edits `.masque/config` directly (e.g.
adding a new admin). The DB is never reloaded — it's the source of truth
while running.

## Implementation

### Step 1: Move admin.c → admin/admin_cmd.c

No logic changes. Just restructure. Update includes, adjust Makefile.
Delete old `admin.c`.

### Step 2: Add store iteration functions

```c
// store/store.h — add:
typedef void (*bp_foreach_fn)(const char *logic, const char *name,
                              const char *path, void *ud);
void store_blueprint_foreach(masque_store_t *s, bp_foreach_fn fn, void *ud);

typedef void (*facade_foreach_fn)(const char *id, const char *path,
                                  const char *name, int is_default, void *ud);
void store_facade_foreach(masque_store_t *s, facade_foreach_fn fn, void *ud);

typedef void (*logic_foreach_fn)(const char *logic, const char *bp,
                                 const char *facade, int auto_launch, void *ud);
void store_logic_foreach(masque_store_t *s, logic_foreach_fn fn, void *ud);

typedef void (*pref_foreach_fn)(const char *key, const char *val, void *ud);
void store_pref_foreach(masque_store_t *s, const char *facade_id,
                        pref_foreach_fn fn, void *ud);

int store_facade_set_default(masque_store_t *s, const char *id);
```

Each uses `sqlite3_exec` with a callback. Callback pointers are only valid
during the call — admin handler copies into response buffer within callback.

### Step 3: Add admin/admin_state.c

Handlers for STATE_BLUEPRINTS, STATE_FACADES, STATE_LOGICS, STATE_PREFS,
STATE_REFRESH. Each handler:
1. Query store via foreach
2. Build response with msg_begin + packed entries
3. Send via msg_send

### Step 4: Add admin.h

```c
int admin_handle(masqued_t *m, int handle, uint8_t msg_type,
                 const uint8_t *payload, uint16_t len);
```

### Step 5: Update masqued Makefile

```makefile
ADMIN_OBJS = admin/admin_cmd.o admin/admin_state.o
```

## Security

- Admin allowlist is ONLY in `.masque/config` — never in the DB
- `is_admin` set at HELLO time from config, checked before dispatch
- Non-admin CMD_* → ACK with ok=0, msg="not admin"
- STATE_* queries are admin-only (same gate)
- DB is the operational source of truth for everything except the allowlist
