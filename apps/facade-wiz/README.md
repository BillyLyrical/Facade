# facade-wiz

Optional **first-run wizard** under squiz — no facaded, no systemd, no admin.

Batch truth stays in `tools/setup.sh`. This app only collects choices and
writes the same config/DB patterns, then exits.

## Build / run

```sh
tools/setup.sh
make -C apps/facade-wiz install

squiz -f "$HOME/bin/veneer" \
      -b "$HOME/.facade/apps/facade-wiz/facade-wiz.face" \
      -l "$HOME/bin/facade-wiz"

# then enable facaded as usual:
systemctl --user enable --now facaded
```

## What you can pick

Default face · font size · optional style file name · optional i18n import.

Ongoing admin after facaded is up: **groucho** (and **fonzie** for fonts).

Design notes for agents: [`plan.md`](plan.md)
