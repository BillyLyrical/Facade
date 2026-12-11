Here’s a test regime grounded in `HANDOFF.md`, the V4 SM, and what `countdown` actually does today.

---

## What you’re proving

1. **V4 three-way shutdown** holds under a real multi-window app (not just `mock_face`)
2. **1↔2 window switch** is seamless (hide-first cutover, no flicker/ghost/double-close)
3. **Renderer swap on the fly** (`CMD_SWITCH_FACE`) survives the same app

Existing green baseline: `make -C test/lifecycle test` → **20/20**. Always re-run that first; countdown is the *system* test, not a replacement.

---

## Pre-flight (countdown)

### Fixed in `countdown.c` (do not re-litigate)

| Issue | Fix |
|--------|-----|
| Toggle used raw close+register | `reload_blueprint()` now calls `facade_bind_reload()` (bind sets `reloading`, suppresses FACE_CRASHED / LAST_SURFACE SM side-effects). App still keeps `g_reloading` so `on_surface_closed` cannot exit mid-toggle. Toggle ignored while a reload is in flight. |
| Surface tracking only when `count==0` via `facade_bind_surface_id()` | Each poll runs `adopt_bind_surfaces()` over `facade_bind_surface_count` / `_at`. `g_dead[]` prevents re-adopting user-closed sids bind still lists; dead list cleared on reload so sid reuse works. |
| `log` var never pushed | `g_log` + `note()` on start/stop/reset/toggle/done; `push_display()` sends `log` with `count` / `status`. |
| `g_reloading` stuck if replace never completes | Cleared when the first new surface is adopted; cleared immediately on reload failure (exits if no surfaces remain). |

### Still open

| Issue | Where | Why it matters |
|--------|--------|----------------|
| **`facade_bind_reload` is still close+register** | `bind.c` | Wire-level seamless cutover is `CMD_RELOAD_BLUEPRINT` → `REPLACING` + `CMD_HIDE_SURFACE`. Compare in Phase 3 if toggle still flickers. |

**Fixed:** `tools/update.sh` (and `clean.sh` / `deploy.sh` / `test_harness.sh`) now use `facade/src/broker/facaded`, not `facade/src/facaded/`. Docs under `facade/doc/` and todo notes may still be stale — ignore path-only drift there.

### Long-term: move plumbing into bind

The surface table / dead-sid / adopt / reload-gate logic in countdown is **app-side workaround for bind gaps**, not a template for every Facade app. If Phase 1 is green, fold into bind (all languages):

1. **`SURFACE_CLOSED` drops the sid** from bind’s surface list (kills `g_dead[]`).
2. **While `b->reloading`, suppress `on_surface_closed`** the same way FACE_CRASHED / LAST_SURFACE are suppressed (kills app `g_reloading` for close notices).
3. **Ready signal after OK_SURFACE** (e.g. `on_surface_ready(sid)` or document that enumerating after poll is enough) so apps do not poll-adopt (kills `adopt_bind_surfaces()`).

Apps should keep only *policy*: exit when the last window closes outside a reload, ignore face crash mid-swap, push vars. Until then, countdown’s block is the reference workaround — copy it knowingly, do not treat it as the long-term API.

---

## Environment

```bash
# Isolated home so you don't trash ~/.facade mid-test
export FACADE_HOME=~/dev/Facade/tmp/countdown-test   # or test/countdown/tmp/.facade
# Blueprint path the app uses: $FACADE_HOME/apps/countdown/*.face
# Install blueprints there (Makefile install uses identity.sh — may need manual copy)

# Libraries
export LD_LIBRARY_PATH=$HOME/dev/nng/build:facade/lib:$FACADE_HOME/lib

# Logs (clear first per AGENTS.md)
rm -f "$FACADE_HOME/log/"*.log
# Also watch: facaded log, countdown.log, veneer/rapture logs under ~/dev/tmp/
```

Prefer **veneer** first (has `on_hide`, prompt, multi-window). rapture second (`on_hide` = minimize). Skip waxeye until wxWidgets.

Short grace timers for interactive runs (mirror lifecycle harness):

```ini
[broker]
close_grace_ms = 1500
prompt_grace_ms = 5000
face_kill_ms = 2000
```

---

## Regime — four phases

### Phase 0 — Regression gate

| # | Action | Pass |
|---|--------|------|
| 0.1 | `make -C test/lifecycle test` | 20/20 |
| 0.2 | Build facaded + bind + face + veneer + countdown | clean |
| 0.3 | `grep -E 'FAIL|UAF|segfault' "$FACADE_HOME/log/"*` after a cold start | none |

Stop if 0.1 fails — don’t debug countdown against a red SM.

---

### Phase 1 — Happy path + 1↔2 window (core demo)

Manual golden path (eyeball + log assert):

| # | Step | Expected (log / visual) |
|---|------|-------------------------|
| 1.1 | Start facaded; run `countdown` | `surface N ready`; one window “Countdown - Single” |
| 1.2 | Start → tick → Stop → Reset | vars update; no SURFACE_CLOSED |
| 1.3 | **Toggle → 2-window** | Prefer: `REPLACING` → `HIDE_SURFACE` → `NEW_SURFACE` → `OK_SURFACE(HOT_RELOAD)`; **no** `SURFACE_CLOSED(USER_CLOSED)`; windows hide then reappear (no double windows) |
| 1.4 | Both windows show same `count`; Start from either | both update (after `log` push fix) |
| 1.5 | **Toggle → 1-window** | same cutover; second window gone; app still alive |
| 1.6 | Repeat 1.3–1.5 **×5** | no leak of surfaces, no `FACE_CRASHED`, no growing `surface_count` |
| 1.7 | User X on last window | `SURFACE_CLOSED(USER_CLOSED, remaining=0)` → app exits; face torn down after grace |
| 1.8 | Relaunch; Toggle to 2-window; X on **one** window | `remaining=1`; app **stays**; other window lives; close last → exit |

**Log greps (facaded):**

```bash
grep -E 'SM:|REPLACE|HIDE_SURFACE|SURFACE_CLOSED|OK_SURFACE|FACE_READY' "$FACADE_HOME/log/facaded.log"
grep -E 'SURFACE_CLOSED|switching|exiting|FACE_CRASHED' "$FACADE_HOME/log/countdown.log"
```

**Seamless criteria (1.3):**

- No `USER_CLOSED` / `APP_CLOSE` during toggle  
- Exactly one `HIDE_SURFACE` + one `OK_SURFACE` per surface  
- No orphan veneer windows (visual)  
- App never hits `on_disconnected` / `g_remaining=0` mid-toggle  

---

### Phase 2 — Three-body shutdown matrix (countdown as victim)

Each row: run, capture facaded + countdown + face logs, note reason codes.

| # | Scenario | How | Expect |
|---|----------|-----|--------|
| 2.1 | User X, 1 window | click X | `USER_CLOSED`, remaining=0, clean app exit |
| 2.2 | User X, 2 windows, one then other | click each | remaining 1→0; app exits only on last |
| 2.3 | Force Close path | if prompt appears: Force | `USER_FORCE_CLOSED` → DEAD |
| 2.4 | Reopen OK | app `reopen_surface` (needs a hook or temp patch) | `REOPEN_OK`, same tree, no rebuild |
| 2.5 | App SIGTERM | `kill -TERM $countdown_pid` | `APP_QUIT` (or documented mapping); face CLOSE; no zombie face |
| 2.6 | App SIGKILL | `kill -9` | `APP_CRASHED`; face torn down; **no** infinite respawn |
| 2.7 | Face SIGKILL | `kill -9` veneer pid | `FACE_DISCONNECT` → REPLACING → respawn; `OK_SURFACE(FACE_RESTARTED)`; countdown `on_face_crashed` **not** fatal if reload flag set; vars replayed |
| 2.8 | Close during reload | Toggle then immediately X | no double-free; either finish replace or clean DEAD; no UAF in facaded log |
| 2.9 | Grace expiry | app ignores `SURFACE_CLOSED` (temp stub) | `TIMEOUT` → face CLOSE_ACK |
| 2.10 | Admin close | groucho / `facade_bind_cmd_close_surface` | reason `ADMIN_CLOSE` (not misleading FACE_CRASHED if Phase 3 landed) |

**Process hygiene after each row:**

```bash
pgrep -a 'facaded|veneer|countdown'   # expect only intentional survivors
# no zombies
ps -o stat,pid,cmd -C veneer,countdown,facaded
```

---

### Phase 3 — Renderer swap (ambitious goal)

Prereq: Phase 1 green with veneer; rapture built; both registered in config/DB.

| # | Step | Expect |
|---|------|--------|
| 3.1 | Steady state: countdown 1-window on veneer | running |
| 3.2 | Admin `CMD_SWITCH_FACE` → `rapture` (groucho or bind admin) | `REPLACE(FACE_SWAP)` → hide veneer → spawn rapture → `OK_SURFACE(FACE_SWAP)` → app reconnects; **countdown keeps running**; var cache replay (count/status survive) |
| 3.3 | Same with **2-window** blueprint | both windows on new renderer; no veneer ghost after `face_kill_ms` |
| 3.4 | Swap while counting | timer keeps ticking across swap |
| 3.5 | Swap veneer→rapture→veneer ×3 | no fd/socket leak; facaded session stable |
| 3.6 | Kill new face right after swap | `FACE_RESTARTED` recovery still works post-swap |
| 3.7 | Toggle windows **after** a swap | Phase 1 still holds on the new renderer |

**Fail if:** app disconnects on swap, count resets to 100 without Reset, both renderers show windows simultaneously beyond kill grace, or `switch_face_type` misuse (crash path must not use swap-only field — HANDOFF “Do not break”).

---

### Phase 4 — Soak / race (optional but cheap)

| # | Action | Pass |
|---|--------|------|
| 4.1 | Scripted: toggle every 2s ×50 | no surface id exhaustion (u8 wire limit ≤255), no memory growth in facaded |
| 4.2 | Random: X / toggle / `kill -9` face in a loop | always returns to clean process table |
| 4.3 | Leave 2-window idle `face_kill_ms+5s` with app alive | face may kill; app survives; re-register/reopen behavior documented |

---

## What to record (per scenario)

- facaded: `SM: …` lines, reason codes, `OK_SURFACE` reason byte  
- countdown: `SURFACE_CLOSED sid reason remaining reloading`  
- face: hide / destroy / FACE_READY  
- Visual: flicker, ghosts, wrong window count  
- Pass/fail + repro command  

Suggested log layout: `test/countdown/log/` + `test/countdown/tmp/` (AGENTS.md), even for manual runs.

---

## Suggested order of work

1. **Fix pre-flight** (reload vs close+register; surface enum; `log` var) — otherwise Phase 1 is noisy  
2. **Phase 0** regression  
3. **Phase 1** until 1↔2 is boring  
4. **Phase 2** matrix (2.1, 2.2, 2.7 first — highest value)  
5. **Phase 3** swap  
6. Phase 4 only if 1–3 are green  

---

## Open questions for you

1. **Toggle path:** migrate to `facade_bind_reload()` for the real seamless test, or keep close+register as a deliberate contrast case?  
2. **2 windows = 1 surface?** Confirm intended model (veneer multi-window per surface). If it’s ever 2 surfaces, countdown’s tracker must change first.  
3. **Reopen (2.4):** wire a test signal in countdown (`reopen` → `facade_bind_reopen_surface`) so Phase 4 scenario 1 is exercisable without groucho?  
4. **Auto vs manual:** Phase 1–2 could become `test/countdown/` with mock or real veneer; Phase 3 likely stays semi-manual (visual). Worth scripting?

I can turn this into `test/countdown/plan.md` (or a checklist under `HANDOFF.md`) and/or patch countdown’s pre-flight issues next — say which you want first.
