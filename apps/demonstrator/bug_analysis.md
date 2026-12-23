# Bug 5 — face-switch loses current bound-var values

Status: **CLOSED — fix landed + harness-verified + tour switch-back
verify passed (2026-12-23). Debug tags stripped (all 9 files +
`var_debug.h` deleted, plus the temporary `bind_log_ctor` in bind.c).**
Automated repro of the exact tour path (Stage B narrator → flint →
veneer) shows the welcome narration re-applied on the veneer TextArea
after switch-back (`test/demonstrator/bug5_switchback.py`, 10/10).

Verdicts:

| Hyp | Outcome |
|-----|---------|
| H1 (drop before widgets) | **Confirmed → fixed** (libfacade-face stash + mark_built) |
| H2 (wrong surface / empty cache) | **Not repro’d** after H1 fix + tour verify |
| H3 (visage options gate) | **Confirmed → fixed** (push on ready + app snapshot repaint) |
| H4 (OK_SURFACE / listen URI race) | **Not repro’d** after H1 fix + tour verify |

Separate (not Bug 5): **multi-window bind-map flake** — Phase 3 `s2`
missing `count`; pre-existing gap, tracked outside this file (see §7).

Symptom (handoff §5):

> After CMD_SWITCH_FACE (visage) back to veneer the narration is empty
> on the current screen; it returns on the next one. Same root as the
> missing dandy dropdowns: a freshly attached face gets the *default*
> values, not the current bound-var values.

Related handoff notes:

- Visage ComboBox (`apps/visage/main.c:186-194`) only pushes `face_options`
  when the joined string changes — a reattached face never resees options.
- "Must be fixed (user: def needs fixing); the guide must not paper over it."

---

## 1. What we already proved (repro, not theory)

Scratch harness: `_tmp/var_replay/` (repro.c + mock_face).

| Path | Result |
|------|--------|
| `CMD_RELOAD_BLUEPRINT` (same face, HOT_RELOAD) | mock_face received `VAR … CURRENT_VALUE` a second time |
| `CMD_SWITCH_FACE` → second face type (FACE_SWAP) | **new** mock_face process received `VAR … CURRENT_VALUE` |

Evidence (abridged):

```
REPRO: set var rc=0 sid=1
REPRO: reload sent rc=0
REPRO: after reload ready=1 reason=5
mock_face VAR s1/1 … val='CURRENT_VALUE'          # first send
mock_face VAR s1/1 … val='CURRENT_VALUE'          # replay after reload

REPRO: switch_face mock2 rc=0
REPRO: after switch ready=1 reason=6
mock_face VAR s1/1 … val='CURRENT_VALUE'          # new pid, after FACE_SWAP
```

Conclusion: **libfacade-bind `var_cache` replay works on both REPLACE
shapes.** The missing-text bug is therefore *downstream of the wire*
(face-side apply), *upstream of the wire* (cache empty / wrong surface),
or a **timing window** the mock does not exercise.

`bind: replaying N cached vars` never showed in `repro.log` because
libfacade-bind has its own `facade_log_fp` BSS (process-local). Use
mock_face VAR receipt as ground truth; we will fix bind-log capture
in the debug pass.

---

## 2. Why this is a 3-body coordination dance

Three processes mutate one surface's visible text:

```
  app (bind)                broker (facaded)              face (veneer/dandy)
  ─────────                 ────────────────              ──────────────────
  var_cache[sid]            REPLACE / swap / hide         tree + widgets
  send_var_string ────────► forward / direct face_conn ─► on_var → widget
         ▲                         │                            │
         │                    OK_SURFACE(uri, reason)            │
         └──── reconnect ◄────────┘                              │
              replay cache                                       │
                                                                 ▼
                                                    rebuild_tree (g_idle_add)
                                                    widget_build_tree → w->gtk
```

Same family as the 3-body close problem: **each side assumes another
side has already finished.** Close had hide → destroy → ack ordering
bugs. Var restore has tree → build-widgets → ready → replay ordering
bugs.

Wire order that *should* hold after a swap:

1. face gets NEW_SURFACE tree (bindings registered in `face_parse_tree`)
2. face builds widgets (`w->gtk` non-NULL)
3. face sends FACE_READY
4. broker `finish_replace` → `OK_SURFACE(uri, reason)`
5. bind reconnects to new uri, `bind_var_cache_replay`
6. face `on_var` applies cached values onto live widgets

If (5) happens before (2), veneer drops the var:

```c
/* faces/veneer/main.c on_var */
if (!w || !w->gtk) { log_warn("on_var: no widget for node %u …"); return; }
```

flint has the same gate (`w->fl`). mock_face has **no** widget gate —
that is why the repro "works" and the tour does not.

---

## 3. Hypotheses (ranked; each has a log probe)

### H1 — face drops vars before widgets exist (most likely)

**Claim.** Replay (or a live send) arrives while `rebuild_tree` is still
queued (`g_idle_add` from `on_done`). `on_var` sees `!w->gtk` and
returns. Widgets later paint the blueprint `default(...)`.

**Why the default text appears.** `face_tree.c` **skips** the binding
default when parsing `Var[bind("narration") default("…")]`. The tree
node has *no* PROP_TEXT. `widget_build_tree` then uses its own fallback
(`""` / "Button" / …). If a later path *does* surface the default, or
the TextArea shows placeholder/hint, the user sees "the default" while
the cached value was dropped.

**When it bites.** Attach-live REPLACE (`replace.c:100-118`): broker
calls `sm_run(FACE_READY)` **immediately** without waiting for the face
to rebuild. OK_SURFACE + replay can land before `rebuild_tree` runs.

Fresh spawn path (`main()` wait_for_tree → build → FACE_READY) is
ordered correctly — unless GTK idle rebuild re-runs after ready.

### H2 — replay targets the wrong surface / cache is empty — NOT REPRO'D

**Verdict (2026-12-23):** not repro’d after the H1 stash/flush fix and
the 10/10 tour switch-back verify. No `APP surface_remove` during swap
observed on the closed path; cache held the welcome text through FACE_SWAP.
Left here as a residual only if a future multi-window / close-during-swap
run shows empty replay.

**Claim.** Demonstrator `safe_var` only sends when `tour.bind.surface_id`
is set; during the swap gap sends fail and the value is **not queued**
(only queued when surface_id is falsy). `facade_bind_send_var_to` does
update `var_cache` before send — so cache should still hold the last
good value unless the surface row was removed.

`bind_surface_remove` frees the cache (`bind.c:165`) and is called from
`CLOSE` and `SURFACE_CLOSED`. A swap should **not** close the surface.
If it does (or Python's surface_id goes 0 and a later REGISTER creates a
new row), replay has nothing.

### H3 — visage `last_face_opts` (side bug, same "fresh attach" theme)

Not the narrator text, but the dandy empty `<select>`. App-side: options
push is change-gated. Even with perfect face-side buffering, a reattached
face never gets a push if the string is unchanged **and** the var was
never cached (or the cache was dropped). Fix separately; do not paper
over with a guide repaint.

**Fixed** (app-side): `on_surface_ready` → `push_options()` re-pushes
`app_options` + `face_options`. STATE_* change-gate stays (2.5s poll).

### H4 — broker OK_SURFACE / face URI race — NOT REPRO'D

**Verdict (2026-12-23):** not repro’d after the H1 fix + tour verify —
replay reached the reattached veneer (textarea text present in log).
Not re-instrumented on the stripped debug plan; closed for the tour path.
Reopen if `reconnect failed` shows up on a real two-seat / swap-back run.

Replay goes to `existing->face_conn` after reconnect to the URI in
OK_SURFACE. If OK_SURFACE is sent before the new face's listen socket is
up, `ipc_client_connect` fails, `bind_sm` logs `reconnect failed` and
**skips replay** (returns 0). mock_face used pid-unique listen paths
after our fix; veneer uses `unix:///tmp/veneer-%u.sock` (session only) —
two seats / swap-back can collide or connect to a stale path.

---

## 4. Debug-log plan — HISTORICAL (tags stripped 2026-12-23)

**Do not re-add.** All tags below were removed once the H1 fix landed;
`var_debug.h` is deleted. Used to confirm H1 / kill the widget-gate
theory. H2 and H4 were closed by tour verify, not by a wholesale fill-in
of §4.7 — that table was never completed as a single instrumented run.

Goal: one tour run (veneer → visage → veneer) produces a single timeline
that confirms or kills H1–H4. Every log line is pid-tagged and names the
body (APP / BRK / FACELIB / VENEER).

### 4.1 libfacade-bind (APP)

| Where | Line |
|-------|------|
| `bind_var_cache_update` | `APP cache_put sid=%u name='%s' type=%u len=%u` |
| `bind_var_cache_free` | `APP cache_free sid=%u count=%d` |
| `bind_var_cache_replay` | `APP replay_begin sid=%u n=%d` + `APP replay_send sid=%u name='%s'` |
| `bind_sm` reconnect | `APP reconnect sid=%u uri='%s' reason=%u` / `APP reconnect_fail …` |
| `bind_sm` first-connect | `APP auto_connect sid=%u` (no replay — expected) |
| `bind_surface_remove` | `APP surface_remove sid=%u` |
| `facade_bind_send_var_to` | `APP send_var sid=%u name='%s' rc=%d` |

Also: open bind's log to the **same** file as the repro (call
`log_init` from a tiny constructor, or set `FACADE_LOG_FILE` and
`facade_log_open` once). We currently cannot see `replaying` at all.

### 4.2 libfacade-face (FACELIB)

| Where | Line |
|-------|------|
| `face_parse_tree` start/end | `FACELIB tree s%u/%u nodes=%u` |
| binding register | already has `BIND: var='%s' …` — prefix `FACELIB` |
| `face_bind_dispatch_var` | `FACELIB var_in s%u/%u name='%s' type=%u` + `FACELIB var_drop_no_binding` |
| `handle_surface_gone` / hide | `FACELIB gone s%u/%u` / `FACELIB hide …` |

### 4.3 veneer (VENEER)

| Where | Line |
|-------|------|
| `on_widget` / `on_prop` (debug, very chatty — gate on env `VAR_DEBUG=1`) | `VENEER node=%u type=%d` |
| `on_done` | `VENEER done s%u/%u tree_ready=%d rebuilding=%d windows=%d` |
| `g_idle_add(rebuild_tree)` | `VENEER rebuild_queue s%u/%u` |
| `rebuild_tree` entry/exit | `VENEER rebuild_begin` / `VENEER rebuild_end win=%d` + which nodes got `w->gtk` |
| `on_var` **before** the `!w->gtk` guard | `VENEER var_in s%u/%u node=%u prop=%d val='%.40s' gtk=%p` |
| `on_var` drop | `VENEER var_drop_no_gtk node=%u` (the smoking gun for H1) |
| `on_var` apply | `VENEER var_apply node=%u widget=%s` |
| `facade_face_ready` | `VENEER face_ready s%u/%u` |

### 4.4 broker (BRK)

| Where | Line |
|-------|------|
| `lifecycle_effects_begin_replace` | `BRK replace_begin s%u/%u target='%s' old_face=%d` |
| attach-live branch | `BRK attach_live face='%s' pid=%d` (H1: this fakes FACE_READY) |
| spawn branch | `BRK spawn_face '%s'` |
| `lifecycle_effects_finish_replace` | `BRK ok_surface s%u/%u uri='%s' reason=%u` |
| `session_switch_face` | already logs SWITCH — prefix `BRK` |

### 4.5 visage (APP)

| Where | Line |
|-------|------|
| `last_face_opts` push / skip | `VISAGE push_face_options '%s'` / `VISAGE skip_face_opts (unchanged)` |
| `surface_ready` / repaint | `VISAGE surface_ready sid=%u` |

### 4.6 Capture + read procedure

```bash
# clean slate
rm -f /tmp/var-debug.log
# run tour with VAR_DEBUG=1; all four bodies log to one file
# (bind/face/veneer via facade_log_open("/tmp/var-debug.log"),
#  broker already uses $FACADE_HOME/log/facaded.log — symlink or
#  copy both into one timeline with `sort -k1`)

# human: start tour → Next until narrator text is set →
#        visage Try (veneer → dandy/flint) → Try back to veneer →
#        note empty narration → Next (should return)
```

Single-pass grep:

```bash
grep -E 'APP |BRK |FACELIB |VENEER |VISAGE ' /tmp/var-debug.log \
  | grep -E 'replay|var_|ok_surface|replace|rebuild|face_ready|cache_|attach|spawn|options'
```

### 4.7 Decision table (after one instrumented run)

| Observation | Verdict | Fix layer |
|-------------|---------|-----------|
| `APP replay_send` exists, no `VENEER var_in` | face never got it (H4 / listen uri) | bind reconnect or face listen path |
| `VENEER var_drop_no_gtk` after `APP replay_send` | **H1 confirmed** | **libfacade-face buffer** |
| `VENEER var_apply` then empty text | widget mapping / TextArea (flint #4) | veneer widget map |
| No `APP cache_put` for `narration` after first say | H2 | demonstrator `safe_var` queue |
| `APP surface_remove` during swap | H2 | bind must not free cache on REPLACE |
| `VISAGE skip_face_opts` + empty select | H3 | visage always push on ready |

---

## 5. Fix (landed 2026-12-23 — H1)

**libfacade-face buffers bound vars until the seat is built.**

Rationale (matches the 3-body close lesson):

- The **face library** is the only body that knows both "binding exists"
  and "has the face consumed the tree" — but widget construction is
  face-specific (GTK idle, FLTK, DOM).
- Therefore the buffer API is in libfacade-face; the **face** reports
  "seat ready to paint" (or flushes) when widgets exist.
- App stays dumb (just `send_var`); broker stays dumb (lifecycle only).
  No guide repaint (explicit non-goal).

Sketch (semantics, not syntax):

1. `face_bind_dispatch_var` always stores `(session, surface, name) →
   last value` in the face-lib binding row (it already has the row).
2. If the face has not yet signalled "writable" for that surface, the
   lib **queues** delivery instead of calling `on_var`.
3. Face calls something like `face_surface_mark_built(sid)` at the end
   of widget build (veneer `rebuild_tree`, flint after `widget_build_tree`,
   dandy after DOM apply). Lib then flushes the queue via `on_var`.
4. Subsequent vars go straight through (no extra latency).
5. `on_close` / `SURFACE_GONE` clears the queue (same as close 3-body:
   don't replay into a dead seat).

This also fixes H3's face half (dandy gets options if the app sent them
once and cache replay runs). Visage's change-gate is still a separate
one-line app fix.

Alternative rejected for now:

- Broker waits for a "widgets ready" ack before OK_SURFACE — adds a
  third handshake and another deadlock class (same trap as close).
- Guide repaint on `surface_ready` — user forbade papering over.

---

## 6. Out of scope (keep out of this bug)

- Issue 6/7 (i18n buttons, language-flip recenter) — coupled to
  `bind.reload()`, different problem.
- Flint TextArea (#4) — widget mapping, observe first.
- Stage C brochure / Close beat — already shipped.

---

## 7. Log

| Date | Note |
|------|------|
| 2026-12-23 | Repro proves bind `var_cache` replay on HOT_RELOAD + FACE_SWAP. Bug is face-side apply / timing. Debug plan written. |
| 2026-12-23 | Debug tags landed (APP/BRK/FACELIB/VENEER/VISAGE → `/tmp/var-debug.log`). `MOCK_REBUILD_MS` widget gate reproduced H1: all 3 VAR deliveries `VAR_DROP_NO_WIDGET`, `widgets_ready` 300ms later with nothing to paint. |
| 2026-12-23 | **H1 fix:** libfacade-face per-surface stash + `facade_face_surface_mark_unbuilt`/`_mark_built`. veneer + flint pair them around async rebuild; mock_face same. Re-run: stashed `narration` flushed at `widgets_ready` — `VAR CURRENT_VALUE` appears. Default remains built (sync faces unchanged). |
| 2026-12-23 | Harness verify: stash + flush delivers `CURRENT_VALUE` at `widgets_ready` on both HOT_RELOAD and FACE_SWAP. lifecycle 20/20. face_vars H1 paths green (initial / release / swap-back) once `/home/clam/dev/tmp` exists for veneer logs; Phase 3 2-window bind-map check still flaky (s2 missing `count`) — pre-existing multi-window gap, not H1. |
| 2026-12-23 | HOT_RELOAD note: `surface_alloc` fails when the pair is still live → tree is **not** re-parsed. Attach-live after `SURFACE_GONE` (switch back) is the real H1 window — `on_done` → `g_idle_add` rebuild vs immediate `OK_SURFACE`+replay. |
| 2026-12-23 | **H3 fix:** visage `push_options()` on `on_surface_ready` — reattached face resees `face_options`/`app_options` even when the joined string is unchanged. STATE_* change-gate kept (poll is 2.5s). Separate from H1. |
| 2026-12-23 | **H3 class fix:** apps re-publish their whole var snapshot on `on_surface_ready` (`9a296ee`) — demonstrator `repaint()` walks `_last_vars`, brochure/fonzie/groucho/hello/facade-acme same shape. This is the app-side half; H1 stash is the face-side half. |
| 2026-12-23 | Post-`10e40e9` note: same-face HOT_RELOAD now sends `SURFACE_GONE` before the re-emit so `surface_alloc` re-parses (that was the "old tree sticks" case in the 10:02 log note above). Geometry save/restore added in veneer. This is the *language-flip* reload path, not the face-swap path — see handoff issue 7 and `facade/doc/i18n.md`. |
| 2026-12-23 | Human tour run: i18n flips moved onto **Countdown** (not the narrator) and worked — different languages showed on Countdown's buttons, including the Blueprint-`Translate[]` fallback words. Switch-face-back path was not exercised in that run (closed later same day — see bottom row). |
| 2026-12-23 | **Debug tags stripped** (§4 plan executed): every `vd()` call and `var_debug.h` include removed from the 9 files, `facade/src/var_debug.h` deleted, temporary `bind_log_ctor` in bind.c removed. Components rebuild warning-clean. §4 below is historical — do not re-add. |
| 2026-12-23 | **Tour switch-back verify closed:** `test/demonstrator/bug5_switchback.py` — Stage B guide welcome narration on veneer → `CMD_SWITCH_FACE` flint → back to veneer → textarea log shows the same non-empty welcome text after switch-back. 10/10 PASS. Exact Bug 5 repro path (same wire as visage Try). |
| 2026-12-23 | **Bug 5 CLOSED.** H1 confirmed→fixed; H3 confirmed→fixed (both halves); **H2 and H4 not repro’d** after H1 + tour verify — marked NOT REPRO'D in §3; residual only. §4 historical; §5 is the landed fix. |
| 2026-12-23 | **Separate issue (not Bug 5):** Phase 3 2-window bind-map flake — `s2` missing `count` after multi-window bind map. Pre-existing multi-window gap; do not reopen Bug 5 for it. Track in handoff / face_vars notes if still failing. |
