# Plan: Config Module

## Purpose

INI-style config parser for `$MASQUE_HOME/config` (or `~/.masque/config`).
Provides `masque_config_t` with defaults derived from `MASQUE_HOME`.

## Files

| File | Purpose |
|------|---------|
| `config.h` | Public API: `config_load()`, `config_free()`, `config_get()`, `config_admin_allowed()`, `masque_home()` |
| `config.c` | Parser implementation — reads INI sections, populates `masque_config_t` |

## Config Sections

| Section | Keys | Purpose |
|---------|------|---------|
| `[broker]` | `listen`, `face_listen`, `db_path`, `blueprint_dir` | Daemon networking and storage paths |
| `[auth]` | `login`, `password` | Authentication credentials |
| `[prefs]` | `admin` | Comma-separated list of logic names allowed admin access |
| `[facade]` | `default`, `font`, `font_size`, + any key=value | Facade defaults and masque-kv stylesheet |

## Defaults

All defaults are derived from `masque_home()`:

| Key | Default |
|-----|---------|
| `listen_uri` | `unix://{home}/sock/masqued.sock` |
| `face_uri` | `unix://{home}/sock/face.sock` |
| `db_path` | `{home}/db/broker.db` |
| `blueprint_dir` | `{home}/apps` |
| `font_size` | 14 |

## Key Functions

- `masque_home()` — returns `$MASQUE_HOME` or `~/.masque`
- `config_load(path)` — parse INI, return `masque_config_t*`
- `config_free(cfg)` — free all strings and struct
- `config_get(cfg, section, key)` — get value by section/key
- `config_admin_allowed(cfg, logic_name)` — check if logic is in admin list

## Notes

- `[facade]` key=value pairs are accumulated as masque-kv stylesheet text in `facade_style`
- If config file doesn't exist, returns defaults silently
- `config_admin_allowed` parses comma-separated list at call time (not cached)
