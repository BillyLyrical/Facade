# facaderade

Shell helper to **start / stop / restart / status** `facaded` with a pid file
when you are **not** using systemd.

**Prefer systemd** when the unit exists (`systemctl --user … facaded`) — see
[`facade/doc/install.md`](../../facade/doc/install.md) → Systemd. This script
is the no-systemd / SSH-X11 fallback only. On systemd boxes, do not mix the two.

```sh
~/bin/facaderade start     # or: facaderade (if ~/bin is on PATH)
~/bin/facaderade stop
~/bin/facaderade restart
~/bin/facaderade status
```

- Installed: `~/bin/facaderade` (`tools/update.sh` — not under `~/.facade/`)
- Home: `$FACADE_HOME` (default `~/.facade`)
- Binary: `$FACADE_BIN` (default `~/bin/facaded`)
- Pid: `$FACADE_HOME/facaded.pid`
- Log: append `$FACADE_HOME/log/facaded.log`

## Only one facaded

Shared sockets and DB mean a second broker breaks the session. The script
**refuses `start`** (exit 1, message on stderr) if any live `facaded` exists
outside its pid file — including a systemd-owned instance. `stop` likewise
warns and refuses when a running broker is not the one it started. `status`
reports who owns the live pid (pid-file vs stray / unit).

Design notes for agents: [`plan.md`](plan.md)
