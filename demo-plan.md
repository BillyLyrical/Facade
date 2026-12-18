# Facade demo plan — run-of-show

> **Goal:** one page you can glance at while demoing. Beats, claims, commands.
> **Story:** X11/VNC ship pixels; Facade ships **structure** (blueprints, vars, signals).
> **Tools on stage:** squiz · facade-acme · facade-ctl · (groucho only if CSS needs a click).
> **Feeds:** PLAN Phase 1 (this script) → Phase 7 (perform).
> **Related:** [`facade/doc/demo_peer.md`](facade/doc/demo_peer.md) (peer topology/INI) · [`INSTALL`](INSTALL) (build only).

---

## Audience / machines / network

| | |
|--|--|
| **Audience** | Builders + LLM-tool folks; skeptics of remote GUI = pixel tunnels |
| **Claim ladder** | structure is a file → agents author it → structure outlives skin/toolkit → structure crosses machines → agents drive seats, not pixels |
| **Machine L (local)** | One box: facaded + veneer/flint/(dandy) + apps + ctl/acme — beats 2–6, 8 |
| **Machine A / B** | Peer QUIC: app on A, face on B — beat 7 (`demo_peer.md`). Same box + LAN IP is fine if no second host |
| **Network** | Local UDS default; QUIC UDP `4433` + shared `quic_psk` on non-loopback. No public internet claim |
| **Runtime home** | `FACADE_HOME` (default `~/.facade`); tests/logs under `test/NAME/` |

**Non-claims (say before asked):** acme is local **bind** (not across QUIC) · ctl runs on the **face host** (no ctl-over-QUIC) · no mTLS/multi-user/mesh · squiz has no swap/seat/peer · flint ignores CSS dialect · acme `screenshot` unreliable · dandy hot-swap with veneer/flint = **TBD one smoke test** (else static aside only).

---

## Beat sheet

### 0 — Hook (30s)

Same problem as X11/VNC: app here, window there.  
**Line:** *Those ship pixels. Facade ships the blueprint.*  
Two promises: **author without rebuilding**, **drive without screenshots**.

---

### 1 — squiz: structure is a file (~1 min)

Preview a `.face` with **no facaded, no systemd**.

```bash
# from repo root (or: tools/demo.sh --countdown)
./facade/src/squiz/squiz \
  -f ./faces/veneer/veneer \
  -b ./apps/countdown/countdown.face \
  -l ./apps/countdown/countdown \
  -- --blueprint ./apps/countdown/countdown.face
```

Or: `./tools/demo.sh --countdown` (builds if needed, ~20s timeout).

| | |
|--|--|
| **Show** | Window from a text file in one command |
| **Claim** | The UI is data; preview needs no runtime |
| **Not** | swap · ctl · multi-app · peer — by design |

**Line:** *squiz is Notepad for blueprints; facaded is the OS they live in.*

---

### 2 — facaded: same file becomes a session (~1 min)

Bring up the real broker + face; app binds; window is a **session** (seat, swap, peer later).

```bash
# facaded running (systemd/user — see INSTALL / facade/doc/install.md)
# face + app per your local setup (veneer + countdown or hello)
# confirm: ~/bin/facade-ctl sessions
```

| | |
|--|--|
| **Show** | Same (or next) blueprint under facaded; `facade-ctl sessions` lists it |
| **Claim** | Now it’s a lifecycle: seats, swap, agents, peers |
| **Bridge** | Everything after this beat runs against **facaded**, not squiz |

---

### 3 — facade-acme: agents author structure (~2 min)

**Role:** bind-side blueprint host — JSON-lines on stdin. User/face picks the renderer; acme does not switch faces.

```bash
make -C apps/facade-acme install   # → ~/bin/facade-acme
~/bin/facade-acme --name demo
```

```json
{"cmd":"load","path":"/home/clam/dev/Facade/facade/apps/countdown/countdown.face"}
{"cmd":"wait","ms":8000,"until":"surface"}
{"cmd":"state"}
{"cmd":"set","var":"…","value":"…"}
{"cmd":"quit"}
```

| | |
|--|--|
| **Show** | One JSON line → window (or `reload` → UI updates); echo the line on screen |
| **Claim** | UI is a stdio pipe, not a GUI builder / rebuild |
| **Always** | `wait` + `until":"surface"` after `load`/`reload` before `set` |
| **Not** | face switch · admin · remote QUIC · HTML/CSS as layout |

**Line:** *acme = author the structure.* Companion: `apps/facade-acme/ai-acme-advice.md`.

---

### 4 — Blueprint swap: structure changes (~1 min)

**Primary (countdown):** click **Toggle View** — 1 window ↔ 2 via `facade_bind_reload()` (`countdown.face` ↔ `countdown2.face`). Logic keeps running.

**Alternate:** acme `reload` with a different `.face` path (if rehearsed greener than countdown).

| | |
|--|--|
| **Claim** | The app didn’t rebuild a UI — it declared a new one |
| **Ladder** | what the UI **is** changed |

---

### 5 — CSS swap: skin changes, structure holds (~1–2 min)

**Faces that honor CSS dialect (2):** **veneer** (GtkCssProvider, hot re-apply) · **dandy** (forwards to browser `<style>`).  
**flint:** FACADE_KV only — CSS ignored (aside at most, not the money shot).

Prepare two tiny stylesheets (repo has `faces/veneer/gtk-aqua.css`; add a plain dark/light pair under `$FACADE_HOME/styles/` as needed).

**Drive (pick greenest before stage):**
1. **groucho** → App Config stylesheet → `CMD_SET_STYLE` (0x57) — live push to matching surfaces  
2. Point style path at file A → apply → swap to file B → apply  
3. Same pair on **dandy** if showing browser face: stylesheet is broker-side data, not GTK-only

| | |
|--|--|
| **Show** | Colors/fonts flip; widget tree unchanged (`acme state` / same signals) |
| **Claim** | How it **looks** changed; what it **is** did not |
| **Ladder** | structure holds; skin optional |
| **Not** | CSS replaces blueprints (layout = `.face` only) |

---

### 6 — Hot-swap renderer: veneer ↔ flint (~1–2 min)

Same blueprint, same vars; GTK3 → FLTK (or reverse) via face switch / `CMD_SWITCH_FACE` path already used in ctl suite / groucho.

| | |
|--|--|
| **Claim** | Renderers are disposable; the blueprint isn’t tied to a toolkit |
| **Ladder** | which **toolkit** draws it changed |
| **dandy** | Only if one smoke test is green: veneer↔dandy live. Else: *third face renders the same bp* static aside — **do not gamble a failed swap on stage** |
| **flint + CSS** | Optional one-liner: skin falls back to toolkit/kv — reinforces portability |

---

### 7 — Network: app A, face B (~3–5 min)

Topology + INI + certs: [`facade/doc/demo_peer.md`](facade/doc/demo_peer.md). Scripted LAN path:

```bash
~/bin/suck -t 20 -T 60 -v ./test/quic/test_net.sh
# expect: N4 E2E: ALL PASS … TWO_HOST: deferred — no second host
# two-host when PEER= + N4_REMOTE=1 (deploy: tools/deploy.sh user@host)
```

Live beats (rehearsed config from demo_peer.md):
1. Host B: `quic_listen` + `quic_psk` + `share`  
2. Host A: matching PSK + `peer = quic://B:4433` + `share`  
3. App on A → face window on B  
4. Optional: blueprint/CSS/swap **while** remote (only if already green; else keep remote static after hello)

| | |
|--|--|
| **Claim** | The wire carries **structure**, not a framebuffer tunnel |
| **Not** | public internet · NAT traversal · mTLS · faces dialing peers alone · acme/ctl “across the wire” as foreign dial |

**Line:** *the window can live on another machine without shipping pixels.*

---

### 8 — facade-ctl: drive the seat, not pixels (~2 min)

**On the face host** (local FACE UDS — honest topology).

```bash
make -C faces/facade-ctl install   # → ~/bin/facade-ctl
~/bin/facade-ctl sessions
```

```json
{"cmd":"take","session":N}
{"cmd":"tree"}
{"cmd":"set","var":"…","value":"…"}
{"cmd":"signal","name":"…"}
{"cmd":"release"}
```

| | |
|--|--|
| **Show** | `tree` matches the window; `signal`/`set` moves UI/app without a mouse; `release` hands seat back |
| **Claim** | Automation by **names** — no xdotool, no OCR |
| **Rules** | refuse `set`/`signal` when not seated; disconnect ≠ release; no bind/admin on default path |
| **Not** | ctl-over-QUIC · `take` on A for `peer://` (sessions-only on A) · screenshots |

**Line:** *ctl = operate the UI.* Companion: `faces/facade-ctl/ai-ctl-advice.md`.

---

### 9 — Close: one screen for agents (~45s)

| Tool | Seat | Job |
|------|------|-----|
| **squiz** | — | Sketch: preview a `.face` |
| **facade-acme** | bind | **Author:** `load` / `reload` / `set` |
| **facade-ctl** | face | **Drive:** `take` / `set` / `signal` / `release` |
| **xdotool / VNC** | pixels | Guess where the widgets are |

**Line:** *Same problem as remote desktop — different payload. Structure in, structure out — agents included.*

Optional if numbers exist (PLAN Phase 2): one RTT/resize figure. Until measured: say *structure on the wire*, not *N× faster*.

---

## Claim ladder (cheat card)

| Beat | Changed | Unchanged |
|------|---------|-----------|
| squiz | — | file → window |
| facaded | lifecycle exists | same bp |
| acme load/reload | **authoring channel** | renderer choice (human) |
| Blueprint swap | **what** the UI is | app logic |
| CSS swap | **how it looks** | structure / signals |
| veneer↔flint | **which toolkit** | blueprint / vars |
| QUIC peer | **where** the window lives | wire meaning |
| ctl | **who drives** (agent vs mouse) | app process |

---

## Rehearsal order (time-boxed)

**Core (must be boring-reliable):**  
1 → 2 → 3 → 4 → 8 → 9  

**Then:** 5 (veneer CSS) → 6 (veneer↔flint)  

**Then:** 7 (LAN `test_net.sh` + live peer if host available)  

**Cut order if late:** dandy CSS · live remote after hello · flint+CSS aside · dandy hot-swap · screenshots anywhere.

**Pre-stage gate:** `tools/test.sh` 11/11 · `make -C test/lifecycle test` 20/20 · `test/quic/test_net.sh` ALL PASS · `facade-ctl` take→set/signal→release once by hand · acme load+wait+set once by hand · CSS apply once on veneer.

---

## Machines checklist

- [ ] Build current (`INSTALL`); `~/bin/{facade-acme,facade-ctl}` installed  
- [ ] `FACADE_HOME` clean enough; styles + countdown blueprints present  
- [ ] facaded up; veneer (+ flint) registered; dandy assets if used (`tools/update.sh` copies them)  
- [ ] Peer INI + `quic_psk` + certs (`tools/quic_certs.sh`) if beat 7 live  
- [ ] Two CSS files if beat 5  
- [ ] Logs path known: `~/.facade/log/` (clear before formal run if required)  
- [ ] This file open on second display / paper  

---

## Status vs PLAN

| PLAN Phase 1 item | This doc |
|--------------------|----------|
| Audience / machines / network one-pager | **this file** |
| Golden path beats (remote) | beats 7–8 + `demo_peer.md` |
| Better-than-X11 numbers | beat 9 optional — Phase 2 measure |
| Agent pitch (ctl + acme) | beat 9 + companions `ai-*-advice.md` |

*Commands match tree as of writing; rehearse before promising on stage. Spec untouched.*
