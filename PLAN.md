# PLAN.md — Hacker News Demo

**Goal:** A Hacker News-worthy demo of Facade in ~2 days. Two beats:
1. **Demonstrator rock solid** — the local self-guided tour (A/B/C) runs flawlessly, every time.
2. **Network demo magic** — app on host B, window appears on host A over QUIC. The "wait, that's native UI over the network?" moment.

**Constraints:** no `facade/spec/**` edits; C99; temp/logs under `test/NAME/`; scratch `~/dev/Facade/tmp/`; lifecycle 20/20 stays green. Install/build docs: **`INSTALL` only**.

---

## Current state (post doc-triage, 2026-12)

### Shipped and stable

- Session/surface model, multi-surface, thread-safe bind library
- QUIC transport + PSK auth in facaded (`HAVE_QUIC`)
- LAN peer golden path green (`test/quic/test_net.sh` ALL PASS)
- Peer redial (2s cadence) — app host outlives face host's start time
- Face swap local: veneer ↔ flintlock ↔ dandy gated run 16/16
- facade-ctl + facade-acme in tree; advice docs present
- i18n end-to-end + stylesheet hot-reload
- lifecycle 20/20; `tools/test.sh` 13/13 green
- INSTALL clean-machine re-verified; year SONAMEs
- Thread-safety contracts frozen (`concurrency.md`, decision C)
- Doc tree sorted: todo/ triaged, parked docs marked, widget catalog de-duped

### Demo assets in tree

- `apps/demonstrator/` — script of record (A1–A9 / B1–B6 / C1–C3), `run.sh`, `demonstrator.py`
- `apps/brochure` — Go markdown companion (network-beat object)
- `facade/doc/demo_peer.md` — peer one-pager (non-claims)
- `faces/veneer/styles/gtk-bluepencil.css` — opening draft skin; A6 flick → aqua/bakelite/… (dull→technicolor)
- veneer Markdown render stack + box fill

---

## Priority 1 — Demonstrator rock solid

The local tour must never fail. Every beat, every time, on a clean machine.

| Item | Status | Notes |
|------|--------|-------|
| Run full A/B/C tour end-to-end, note failures | open | The gate |
| Fix any flaky beats (timing, skin flick, i18n) | open | |
| `DEMO_WALK=1` debug mode verified | open | |
| Clean-machine test: fresh clone + `tools/update.sh` → tour works | open | |
| Stage C network beat: brochure via peer B | partial | LAN green; needs re-verify after doc changes |
| **groucho working** | open | Admin face (faces, prefs, style); needed for the admin/ctl beats and clean-machine setup path |

+ brochure needs to display markdown better

**Done when:** three consecutive clean runs of A/B/C with zero manual intervention.

---

## Priority 2 — Network demo magic

The "app on one host, window on my desktop" moment. Must feel instant and native.

| Item | Status | Notes |
|------|--------|-------|
| Two-host (or two-VM) QUIC path verified | open | `PEER=` + `N4_REMOTE=1` ready; needs deploy target |
| Brochure on B → window via A, zero config beyond PSK | partial | LAN proven; two-host untested |
| Latency acceptable (< 50ms perceived) | open | Measure once on real hosts |
| Peer redial survives face host starting mid-tour | done | `peer.c` 2s cadence |
| Fallback if network fails: degrade gracefully to local | open | Demo must not die on wifi hiccup |

**Done when:** stranger watches app on B, window appears on A, and says "how?"

---

## Priority 3 — Polish (if time permits)

| Item | Status | Notes |
|------|--------|-------|
| `v2025-demo` tag created + pushed | open | One command |
| Phase 4 var delivery gap (running take/release) | open | 3 test fails; not demo-blocking if tour avoids live swap |
| Journal JSONL (bind, opt-in) | open | Design in `todo/journal.md`; nice-to-have for HN post |
| Agent pitch (ctl + acme, "why not xdotool") | open | One screen; building blocks exist |
| Docs stale-link tidy (`actual_command_flow` opcode, `masqued.md` rename) | open | Housekeeping |

---

## Blocked / parked (not this demo)

- Two-host physical machines (no second host available)
- QUIC face swap (needs two-host or netns with root)
- Peer identity product / SSH transport (Committee)
- Dexterity / relay / multi-hop
- Multi-viewer observe / co-drive
- Spec season / widget ID work

---

## Risks

- **Demonstrator flakiness:** timing-dependent beats (skin flick, i18n switch) may race on slow machines. Mitigate: `DEMO_WALK=1` + generous timeouts.
- **Network demo fragility:** wifi hiccup kills the magic moment. Mitigate: fallback to local mode; pre-warm peer connection before tour starts.
- **Var delivery gap:** if demo includes live face swap while app is running, restored face gets zero `on_var`. Mitigate: avoid live swap in HN demo script, or fix the bug first.
- **Clean-machine surprise:** something in `tools/update.sh` breaks on fresh clone. Mitigate: test once before demo day.

---

## Non-goals (this plan)

- Dexterity / relay / multi-hop
- Multi-viewer observe, co-drive, full productization
- Bind Stage 5 wire reload
- Spec season / widget ID work (`facade/spec/` chair-owned)
- Future transports as built features
- SSH as shipped peer transport (Committee N5)

---

## Already banked (reference)

- Local self-guided tour (`apps/demonstrator/`) — script A/B/C, human clicks Next
- `apps/brochure` — Go markdown companion, network-beat object
- veneer Markdown + box fill; GLib criticals gone
- Peer redial; flintlock in tree; dandy late-join improvements
- facade-ctl + facade-acme + face attach API; advice docs
- lifecycle 20/20; test.sh 13/13; face_swap 16/16
- i18n end-to-end; stylesheet hot-reload; Layer 4 DB overrides
- QUIC in facaded; N0–N7 gates green (LAN); auth scaffold + deny-by-default
- INSTALL SoT; docs split (README human / plan.md agent)
- acme look-loop workflow documented; aqua skin in tree
- `facade-identity` C CLI; identity_hash.h
- Thread-safety: concurrency.md, test/contracts green
