# facaderade — pid-file facaded control

## Audience: LLM / dev

Shell wrapper around `~/bin/facaded` for environments **without systemd**.
Installed as `~/.facade/facaderade`. Prefer `systemctl --user` when the unit
exists (`facade/doc/install.md` → Systemd).

## Contract

| Item | Value |
|------|--------|
| Usage | `start \| stop \| restart \| status` |
| Home | `$FACADE_HOME` (default `~/.facade`) |
| Binary | `$FACADE_BIN` (default `~/bin/facaded`) |
| Pid file | `$FACADE_HOME/facaded.pid` |
| Log | append `$FACADE_HOME/log/facaded.log` |
| Stop | SIGTERM → wait ~2s → SIGKILL |
| Start | refuse if live pid in file; write new pid after spawn |

## Non-goals

- No config generation (use `tools/setup.sh`)
- No peer/QUIC setup
- Not a substitute for facaded’s own CLI flags

## Related

- Human overview: [`README.md`](README.md)
- Systemd path: `facade/doc/install.md`
