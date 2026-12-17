# visage

Try faces on a **live** app, then commit the choice to the registry.

## Build / run

```sh
make -C apps/visage install
# config admin list must include visage (and groucho, etc.)

countdown &     # target app
visage
```

1. Pick **app** + **face** → **Try** (hot-swap, no DB write)
2. When happy → **Commit to registry** (next launch uses that face)
3. **Refresh** re-queries sessions/faces (~2.5s)

Admin-only wires: `CMD_SWITCH_FACE`, `CMD_STATE_*`, `CMD_REGISTER_LOGIC`.

Design notes for agents: [`plan.md`](plan.md)
