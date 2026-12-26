# facaderade — pid-file facaded control

## Audience: LLM / dev

Shell wrapper around `~/bin/facaded` for environments **without systemd**.
Installed as **`~/bin/facaderade`** (`tools/update.sh` → `$BIN_DIR`, not
`~/.facade/facaderade`). Prefer `systemctl --user` when the unit exists
(`facade/doc/install.md` → Systemd). Never mix: only one facaded may run.

## Contract

| Item | Value |
|------|--------|
| Usage | `start \| stop \| restart \| status` |
| Home | `$FACADE_HOME` (default `~/.facade`) |
| Binary | `$FACADE_BIN` (default `~/bin/facaded`) |
| Pid file | `$FACADE_HOME/facaded.pid` |
| Log | append `$FACADE_HOME/log/facaded.log` |
| Stop | SIGTERM → wait ~2s → SIGKILL (only pid-file instance) |
| Start | refuse if live pid in file **or** any other live `facaded`; write new pid after spawn |
| Status | show pid-file owner, or stray/unit pid + `owner_hint` |
| Restart | stop must succeed before start (no silent double-spawn) |

### Double-start refusal

`pgrep -x facaded` minus the pid-file pid → any hit aborts `start` with
stderr ERROR + how to stop that owner (`facaded.service` via cgroup →
`systemctl --user stop facaded`; else `kill <pid>`). `stop` on a stray
(no pid-file ownership) warns and returns 1; does not kill what it does not own.

## Non-goals

- No config generation (use `tools/setup.sh`)
- No peer/QUIC setup
- Not a substitute for facaded’s own CLI flags
- Not a substitute for systemd when the unit is installed

## Related

- Human overview: [`README.md`](README.md)
- Systemd path: `facade/doc/install.md`
