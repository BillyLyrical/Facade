# demonstrator

Self-guided Facade tour. One command puts real windows on your desktop
with a narrator window that walks through every piece of Facade one
**Next** click at a time, while your terminal logs the underneath
(commands, packs, wire).

Everything runs straight from the code tree — no install required.

**Design rule #1: you drive every app.** The guide starts processes and
narrates; it never synthesizes clicks or takes an app's bind seat. In
Phase C it prints the broker B / `brochure` commands for you to run (or
you click Next to skip).

## Run

```sh
apps/demonstrator/run.sh                # veneer (GTK3) face (default)
apps/demonstrator/run.sh --face flintlock   # FLTK face
```

Needs `DISPLAY` set and the repo built (see [`../../INSTALL`](../../INSTALL);
`run.sh` runs incremental `make` on startup).

## Tour stages

| Stage | Beats | What it shows |
|-------|-------|---------------|
| **A — squiz** | A1–A9 | No daemon: blueprint as text, veneer face, live CSS hot-reload (skin flick), handoff into sandbox `facaded` |
| **B — facaded** | B1–B6 | Real session: hands-on [`countdown`](../countdown/) (1↔2 window toggle), live face swap in [`visage`](../visage/) (veneer / flintlock), live i18n flip (en → fr → ru → Disney Villain `Onward!`), network door |
| **C — network** | C1–C3 | Two brokers on one box over real QUIC + PSK (human-started), then **you choose** how to test for real: Tier 1 copy payload (user copies — guide never does), Tier 2 clone, Tier 3 agent — full recipes in [`StageC.md`](../../facade/doc/StageC.md) |

## Files & sandbox

- [`script.md`](script.md) — **script of record** (window copy, terminal wire-show, human/guide actions). When code and script disagree, the script wins.
- `demonstrator.py` / `demonstrator.face` — narrator app + process runner.
- Language packs come from the corpus [`i18n/`](../../i18n/) (`en`, `fr`, `ru`, `en-DisneyVillain`). Stage B stages one into the sandbox `apps/demonstrator/i18n/` and imports it into the broker DB — no squiz i18n path.
- Sandbox state & logs: `test/demonstrator/tmp/` and `test/demonstrator/log/`.
- Walk mode (non-interactive): `DEMO_WALK=1` (Phase A) or `DEMO_WALK_ALL=1` (through Phase B), optionally with `DEMO_CAPTURE=<dir>`.

## Related

- Companion network app: [`../brochure/README.md`](../brochure/README.md)
- Peer demo one-pager: [`../../facade/doc/demo_peer.md`](../../facade/doc/demo_peer.md)
- Design notes for agents: [`plan.md`](plan.md)
