# facaderade

Shell helper to **start / stop / restart / status** `facaded` with a pid file
when you are not using systemd.

```sh
~/.facade/facaderade start
~/.facade/facaderade stop
~/.facade/facaderade restart
~/.facade/facaderade status
```

- Home: `$FACADE_HOME` (default `~/.facade`)
- Binary: `$FACADE_BIN` (default `~/bin/facaded`)
- Pid: `$FACADE_HOME/facaded.pid`
- Log: `$FACADE_HOME/log/facaded.log`

Prefer `systemctl --user` when the unit is installed (see
[`facade/doc/install.md`](../../facade/doc/install.md) → Systemd).

Design notes for agents: [`plan.md`](plan.md)
