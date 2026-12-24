# admin/ — Policy Layer

## What is this?

admin/ is facaded's policy layer. Config is initial user-defined defaults.
Once running, the DB and admin/ have the final operational say.

The admin allowlist lives ONLY in `.facade/config` — never in the DB.
This prevents a compromised DB from escalating privileges.

## Responsibilities

- **Access control**: is this session admin?
- **CMD_* writes**: add/remove blueprints, faces, logics, prefs, translations, surfaces
- **STATE_* reads**: query the DB, return lists to admin apps
- **Surface control**: close any surface, reload blueprints, swap faces

## Architecture

```
groucho ──BIND──▶ facaded ──admin/──▶ store (DB)
                    │
                    ├── CMD_* (writes): DB mutations + surface control
                    └── STATE_* (reads): query DB, respond with lists
```

## Wire Format

4-byte small header: `[cmd:u8][session:u16][surface:u8]`
Each command is a flat byte. Jump table dispatch via `admin_handlers[CMD_COUNT]`.

## Protocol

### Write commands (CMD_*)

| Command | CMD byte | Payload | ACK |
|---------|----------|---------|-----|
| ADD_BLUEPRINT | 0x44 | `[logic][name][path]` | STATE_ACK |
| REMOVE_BLUEPRINT | 0x45 | `[logic][name]` | STATE_ACK |
| SAVE_BLUEPRINT | 0x46 | `[logic][name][text]` | STATE_ACK |
| ADD_FACE | 0x47 | `[id][path][name]` | STATE_ACK |
| REMOVE_FACE | 0x48 | `[id]` | STATE_ACK |
| SET_DEFAULT_FACE | 0x49 | `[id]` | STATE_ACK |
| SET_PREF | 0x4A | `[face][key][value]` | STATE_ACK |
| REGISTER_LOGIC | 0x4B | `[logic][bp][face][auto:1]` | STATE_ACK |
| REMOVE_LOGIC | 0x4C | `[logic]` | STATE_ACK |
| ADD_TRANSLATION | 0x4D | `[src_lang][dst_lang][src][dst]` | STATE_ACK |
| SET_LANGUAGE | 0x4E | `[face][lang]` | STATE_ACK |
| CLEAR_CACHE | 0x4F | `[identity]` | STATE_ACK |
| IMPORT_I18N | 0x50 | `[identity]` | STATE_ACK |
| SET_FONT | 0x51 | `[type][path][name]` | STATE_ACK |
| SWITCH_FACE | 0x52 | `[face_type]` | STATE_ACK |
| RELOAD_BLUEPRINT | 0x53 | `[app_filter]` | STATE_ACK |
| ADMIN_CLOSE_SURFACE | 0x54 | `[uint16 surface_id]` | STATE_ACK |
| DECLARE_EXPOSED | 0x55 | `[var_name]` | STATE_ACK |
| DECLARE_ACCEPTED | 0x56 | `[var_name]` | STATE_ACK |
| SET_STYLE | 0x57 | `[face_id][app_identity][path]` | STATE_ACK (+ live CMD_CONFIG push) |
| SET_I18N | 0x58 | `[app_identity][lang][key][value]` | STATE_ACK (+ surface re-emit; empty value = clear level-3 override) |
| SET_NETWORK | 0x5B | `[key][value]` (`net.share`/`net.peers`/`net.quic_listen`; empty value = delete) | STATE_ACK (share hot; peers/listen "restart facaded") |

### Read queries (STATE_*)

| Command | CMD byte | Request | Response |
|---------|----------|---------|----------|
| STATE_BLUEPRINTS | 0x62 | empty | `[count][{app_identity}{name}{path}]...` |
| STATE_FACES | 0x63 | empty | `[count][{id}{path}{name}{is_default}]...` |
| STATE_LOGICS | 0x64 | empty | `[count][{logic}{bp}{face}{auto}]...` |
| STATE_PREFS | 0x65 | `[face]` | `[count][{key}{value}]...` |
| STATE_REFRESH | 0x66 | empty | re-read config, ACK |
| STATE_LANGUAGES | 0x67 | empty | `[count][{lang}]...` |
| STATE_TRANSLATIONS | 0x68 | empty | `[count][{src_lang}{dst_lang}{src}{dst}]...` |
| STATE_FONTS | 0x69 | empty | `[count][{type}{path}{name}]...` |
| STATE_SESSIONS | 0x6A | empty | `[count][{session_id}{name}{identity}{admin}{surface_count}]...` |
| STATE_NETWORK | 0x6E | empty | `[count][{key}{value}{hot:u8}{source:u8}]...` (source 0=unset 1=DB 2=file; includes `net.psk_set` hint) |

## Files

```
admin/
├── admin.h           # Entry point: admin_handle()
├── admin_cmd.c       # CMD_* handlers (writes + surface control), jump table
├── admin_state.c     # STATE_* handlers (reads), jump table
└── plan.md           # This file
```

## Dispatch

```c
typedef int (*cmd_handler_t)(facaded_t *m, int handle,
                             uint16_t session_id, uint8_t surface_id,
                             const uint8_t *payload, uint16_t payload_len);

static cmd_handler_t admin_handlers[CMD_COUNT] = {
    [CMD_ADD_BLUEPRINT]    = handle_add_blueprint,
    [CMD_REMOVE_BLUEPRINT] = handle_remove_blueprint,
    // ...
};

int admin_handle(facaded_t *m, int handle, uint8_t cmd,
                 const uint8_t *payload, uint16_t len) {
    if (cmd >= CMD_COUNT || !admin_handlers[cmd]) return -1;
    /* extract session_id and surface_id from header, call handler */
}
```

## Design decisions

1. **Admin gate dispatch** — facaded.c passes CMD_* to admin_handle(). Self-contained.
2. **config_admin_allowed** — stays in config.c. Allowlist ONLY in config, never DB.
3. **STATE_* response format** — reuse wire string encoding. No new format.
4. **STATE_SESSIONS** — lists all active sessions with surface counts for groucho.
5. **CMD_ADMIN_CLOSE_SURFACE** — admin can forcibly close any surface by id.
6. **CMD_RELOAD_BLUEPRINT** — re-parses and re-sends tree to all matching surfaces.
7. **CMD_SET_I18N** — Layer 4 level-3 override; empty identity = global,
   empty value = clear; re-emits matching surfaces after write.

## Security

- Admin allowlist ONLY in `.facade/config`
- `is_admin` set at HELLO time, checked before every dispatch
- Non-admin CMD_* → ACK with ok=0, msg="not admin"
