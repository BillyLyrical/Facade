# Plan: Config Module

## Purpose

INI-style config parser for `$FACADE_HOME/config` (or `~/.facade/config`).
Provides `facade_config_t` with defaults derived from `FACADE_HOME`.

## Files

| File | Purpose |
|------|---------|
| `config.h` | Public API: `config_load()`, `config_free()`, `config_get()`, `config_admin_allowed()`, `facade_home()` |
| `config.c` | Parser implementation — reads INI sections, populates `facade_config_t` |

## Config Sections

| Section | Keys | Purpose |
|---------|------|---------|
| `[broker]` | `listen`, `face_listen`, `db_path`, `blueprint_dir` | Daemon networking and storage paths |
| `[auth]` | `login`, `password` | Authentication credentials |
| `[prefs]` | `admin` | Comma-separated list of logic names allowed admin access |
| `[face]` | `default`, `font`, `font_size`, + any key=value | Face defaults and facade-kv stylesheet |
| `[transport]` | `quic_listen`, `quic_cert`, `quic_key`, `quic_psk` | QUIC peer listen + demo PSK |
| `[peers]` | `peer` (repeatable), `share` | Broker↔broker dial URIs; apps/`*` allowed to cross |

## Defaults

All defaults are derived from `facade_home()`:

| Key | Default |
|-----|---------|
| `listen_uri` | `unix://{home}/sock/facaded.sock` |
| `face_uri` | `unix://{home}/sock/face.sock` |
| `db_path` | `{home}/db/broker.db` |
| `blueprint_dir` | `{home}/apps` |
| `font_size` | 14 |

## Key Functions

- `facade_home()` — returns `$FACADE_HOME` or `~/.facade`
- `config_load(path)` — parse INI, return `facade_config_t*`
- `config_free(cfg)` — free all strings and struct
- `config_get(cfg, section, key)` — get value by section/key
- `config_admin_allowed(cfg, logic_name)` — check if logic is in admin list

## Notes

- `[face]` key=value pairs are accumulated as facade-kv stylesheet text in `face_style`
- If config file doesn't exist, returns defaults silently
- `config_admin_allowed` parses comma-separated list at call time (not cached)
