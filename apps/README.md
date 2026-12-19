# apps/ — Facade applications

Logic programs that connect over BIND, register a blueprint, and talk to a
face with signals and vars. They never draw.

| App | What it is |
|-----|------------|
| [hello](hello/) | Smallest example — start here |
| [countdown](countdown/) | Timer demo; multi-window toggle |
| [demonstrator](demonstrator/) | Self-guided Facade tour (squiz → facaded → network) |
| [brochure](brochure/) | Go markdown reader/display (tour network companion) |
| [groucho](groucho/) | Admin (faces, apps, prefs, i18n) |
| [fonzie](fonzie/) | Font types browser/assigner |
| [visage](visage/) | Try faces live; commit to registry |
| [facade-wiz](facade-wiz/) | Optional first-run wizard (squiz) |
| [facade-acme](facade-acme/) | JSON-lines host for LLM-driven UIs |
| [facaderade](facaderade/) | start/stop facaded without systemd |

**Writing a new app:** lifecycle, minimal C sample, blueprints, admin
pattern → [`plan.md`](plan.md) (also the agent-facing guide).

**Install / build:** [`../INSTALL`](../INSTALL)
