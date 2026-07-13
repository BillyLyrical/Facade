# admin/ — Policy Layer

## What is this?

admin/ is masqued's policy layer. Config is initial user-defined defaults.
Once running, the DB and admin/ have the final operational say.

The admin allowlist lives ONLY in `.masque/config` — never in the DB.
This prevents a compromised DB from escalating privileges.

## Responsibilities

- **Access control**: is this session admin?
- **CMD_* writes**: add/remove blueprints, facades, logics, prefs, translations, surfaces
- **STATE_* reads**: query the DB, return lists to admin apps
- **Surface control**: close any surface, reload blueprints, swap facades

## Architecture

```
groucho ──BIND──▶ masqued ──admin/──▶ store (DB)
                    │
                    ├── CMD_* (writes): DB mutations + surface control
                    └── STATE_* (reads): query DB, respond with lists
```

## Protocol

### Write commands (CMD_*)

| MSG | Opcode | Payload | ACK |
|-----|--------|---------|-----|
| CMD_ADD_BLUEPRINT | 50 | `[logic][name][path]` | `[ok:1][msg]` |
| CMD_REMOVE_BLUEPRINT | 51 | `[logic][name]` | `[ok:1][msg]` |
| CMD_SAVE_BLUEPRINT | 52 | `[logic][name][text]` | `[ok:1][msg]` |
| CMD_ADD_FACADE | 53 | `[id][path][name]` | `[ok:1][msg]` |
| CMD_REMOVE_FACADE | 54 | `[id]` | `[ok:1][msg]` |
| CMD_SET_DEFAULT_FACADE | 55 | `[id]` | `[ok:1][msg]` |
| CMD_SET_PREF | 56 | `[facade][key][value]` | `[ok:1][msg]` |
| CMD_REGISTER_LOGIC | 57 | `[logic][bp][facade][auto:1]` | `[ok:1][msg]` |
| CMD_REMOVE_LOGIC | 58 | `[logic]` | `[ok:1][msg]` |
| CMD_ADD_TRANSLATION | 59 | `[src_lang][dst_lang][src][dst]` | `[ok:1][msg]` |
| CMD_SET_LANGUAGE | 60 | `[facade][lang]` | `[ok:1][msg]` |
| CMD_CLEAR_CACHE | 61 | `[identity]` | `[ok:1][msg]` |
| CMD_IMPORT_I18N | 62 | `[identity]` | `[ok:1][msg]` |
| CMD_SET_FONT | 63 | `[type][path][name]` | `[ok:1][msg]` |
| CMD_SWITCH_FACADE | 64 | `[facade_type]` | `[ok:1][msg]` |
| CMD_RELOAD_BLUEPRINT | 65 | `[app_filter]` | `[ok:1][msg]` |
| CMD_CLOSE_SURFACE | 66 | `[uint16 surface_id]` | `[ok:1][msg]` |

### Read queries (STATE_*)

| MSG | Opcode | Request | Response |
|-----|--------|---------|----------|
| STATE_BLUEPRINTS | 70 | empty | `[count][{logic}{name}{path}]...` |
| STATE_FACADES | 71 | empty | `[count][{id}{path}{name}{is_default}]...` |
| STATE_LOGICS | 72 | empty | `[count][{logic}{bp}{facade}{auto}]...` |
| STATE_PREFS | 73 | `[facade]` | `[count][{key}{value}]...` |
| STATE_REFRESH | 75 | empty | re-read config, ACK |
| STATE_LANGUAGES | 76 | empty | `[count][{lang}]...` |
| STATE_TRANSLATIONS | 77 | empty | `[count][{src_lang}{dst_lang}{src}{dst}]...` |
| STATE_FONTS | 78 | empty | `[count][{type}{path}{name}]...` |
| STATE_SESSIONS | 79 | empty | `[count][{session_id}{name}{identity}{admin}{surface_count}]...` |

## Files

```
admin/
├── admin.h           # Entry point: admin_handle()
├── admin_cmd.c       # CMD_* handlers (writes + surface control)
├── admin_state.c     # STATE_* handlers (reads)
└── plan.md           # This file
```

## Design decisions

1. **Admin gate dispatch** — masqued.c passes CMD_* and STATE_* to admin_handle(). Self-contained.
2. **config_admin_allowed** — stays in config.c. Allowlist ONLY in config, never DB.
3. **STATE_* response format** — reuse wire string encoding. No new format.
4. **STATE_SESSIONS** — lists all active sessions with surface counts for groucho.
5. **CMD_CLOSE_SURFACE** — admin can forcibly close any surface by id.
6. **CMD_RELOAD_BLUEPRINT** — re-parses and re-sends tree to all matching surfaces.

## Security

- Admin allowlist ONLY in `.masque/config`
- `is_admin` set at HELLO time, checked before every dispatch
- Non-admin CMD_* → ACK with ok=0, msg="not admin"
