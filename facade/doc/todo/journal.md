# Journal — session recording for debug, playback, and advisors

> Status: **Design draft for community discussion** (not implemented)  
> Date: 2026-12-15  
> Related: `../PLAN.md` Phase 4 (app journal, opt-in), `facade/doc/facade_acme.md`, `facade/doc/facade_ctl.md`, `sniffing.md`, `../doc/writing_states.md`  
> Sibling pattern: `../doc/network.md` (spec → build plan → open questions)

## Why this exists

Facade already separates **apps** (bind), **faces** (render), and **facaded** (broker). When something goes wrong — blank label after `FACE_SWAP`, a click that “did nothing,” an agent-driven acme session that drifted — we currently reconstruct the story from **three separate log files** (`~/.facade/log/*.log`, face logs under `/home/clam/dev/tmp/`, and whatever the agent printed). That is archaeology, not playback.

A **journal** is a deliberate, greppable, replayable record of a UI session: what the system was asked to show, what the human/agent did, and what state moved. It is not a replacement for structured daemon logs; it is a **first-class artifact** for:

1. **Debug** — “why is Title empty after release?”  
2. **Playback / rewind** — re-drive an app or a face from a recording  
3. **Advisors** — a Clippy-style (or better) coach that watches the session stream and suggests fixes, without being bolted into the widget tree  

This document is intentionally wide: **where** we record (app / face / broker / all three) is as important as the line format. The demo plan (`../PLAN.md`) only needs a thin opt-in slice; the community should decide the long-term shape before we fossilize the wrong seat.

---

## Goals

### G1 — Debug a single session

- One file (or one correlated set) answers: ordered events, values, reasons, failures.  
- Enough to explain demo-killers: blank vars after swap, missed clicks, stuck `REPLACING`, double TAKE busy.  
- Default **off**; zero cost when off; `0600` when on.

### G2 — Playback / replication

| Mode | What is replayed | Needs |
|------|------------------|--------|
| **App replay** | Feed recorded inbound signals/vars into the same app binary; compare outbound | Blueprint + inputs + code version |
| **Face replay** | Feed recorded outbound vars into a face; observe UI | Blueprint + outbound stream + face type (+ style/i18n if used) |
| **Timeline only** | Human/LLM reads the story | Events + `seq` + reasons (no full state) |

“Replicate the session” for **debug/playback** means G2 timeline + at least one of app/face replay — **not** bit-exact broker scheduling or multi-desktop VNC rewind.

### G3 — Advisor (Clippy, but better)

Longer-term readers over the journal (and optional live tail):

- **Not** modal yellow banners glued to every widget.  
- **Signals over slogans:** “after `FACE_SWAP` you never re-pushed `title`” beats “Have you tried…?”.  
- **Evidence-bound:** every nudge cites `seq` / event lines from *this* session.  
- **Opt-in, offline-first:** advisor can run on a finished JSONL; live tail is optional.  
- **App-local privacy:** advisor for app A must not require shipping app A’s journal to the broker by default.

Clippy’s failure modes to avoid: noise, false confidence, coupling advice to one IDE chrome. Facade’s leverage: the wire already has **names** (vars, signals, reasons) and **structure** (blueprint), so advice can be about *protocol use*, not pixel heuristics.

### G4 — Agent / LLM harness evidence

facade-acme and facade-ctl sessions should leave a trail an agent can `grep` after the fact (`"ev":"ready"`, `"ev":"var_out"`) without scraping daemon logs. Same schema as G1–G3 — one format, many readers.

### Non-goals (this proposal)

- Full-system VNC-style pixel recording  
- Multi-user co-drive audit product (see `../doc/network.md` auth non-claims)  
- Replacing `facade_log` / journald for ops  
- Broker-side var payload mirroring into daemon logs (privacy)

---

## Where to record — App vs Face vs Broker

Recording is a **side effect on a seat’s choke points**. Three seats see different slices of the same session. Do not complect them into one mega-recorder; pick **roles**.

```
        [ human / LLM ]
              │ signals, clicks
              ▼
┌─────────────────────┐     vars, tree      ┌─────────────────────┐
│  FACE seat          │ ◄────────────────── │  APP seat (bind)    │
│  libfacade-face     │                     │  libfacade-bind     │
│  + concrete face    │                     │  + app logic        │
└─────────┬───────────┘                     └─────────┬───────────┘
          │ FACE_* / attach / swap                     │ HELLO/REGISTER/
          │                                           │ VAR/SIGNAL/OK_*
          ▼                                           ▼
┌─────────────────────────────────────────────────────────────────┐
│  BROKER (facaded) — routing, session SM, replace, auth, registry │
└─────────────────────────────────────────────────────────────────┘
```

### A. Record at the App (`libfacade-bind`) — **current assumption for demo**

| | |
|--|--|
| **Sees** | What the app was told (`ready`/`closed`/inbound sig+var) and what it chose to send (outbound sig+var), blueprint load/reload, disconnect/crash callbacks |
| **Misses** | Face-side render failures, stylesheet apply, which face process was attached (unless stamped), broker replace races the app only learns as `ready` reason |
| **Pros** | Exact **intent + logic I/O**; natural home for “did the app re-push after swap?”; no broker coupling; per-app privacy; opt-in per process; works under squiz and facaded |
| **Cons** | Blind to face and broker internals; multi-app sessions need correlation later; `libfacade-bind` log isolation (`--exclude-libs`) means journal must be a **deliberate file write**, not a side effect of `facade_log` |
| **Best for** | G1 app bugs, G2 app replay, G4 acme evidence, thin G3 “your app didn’t re-push” |

**Verdict:** **Right primary seat for the Phase 4 demo journal and for app-level playback.** Keep this as the first implementation.

### B. Record at the Face (`libfacade-face` + concrete face)

| | |
|--|--|
| **Sees** | Tree/prop delivery, widget construction, user gesture → `send_signal`, var apply into widgets, capture/config/hide/close |
| **Misses** | App logic that never hit the wire; broker policy (why replace chose face X) |
| **Pros** | Only place that knows **what pixels/widget state** existed; essential for “user saw empty Title” when the var never arrived *or* arrived and wasn’t applied; face crash/hang evidence |
| **Cons** | One face may serve **many apps** — file must be keyed by `(session, surface)` or it mixes tenants; concrete faces (GTK/FLTK) may want extra private lines; headless `facade-ctl` seat is a special case |
| **Best for** | G2 face replay, visual debug, “did the face apply the var?” |

**Verdict:** **Second seat, same schema family, different `role` field.** Not required for demo golden path; required before claiming full visual playback.

### C. Record at the Broker (facaded)

| | |
|--|--|
| **Sees** | HELLO/REGISTER, attach/take/release, `SWITCH_FACE`/`REPLACE`, spawn pids, PSK/auth failures, store resolves, timers (`kill_deadline`), all sessions |
| **Misses** | App-side values the broker never inspects (it routes, it doesn’t own widget state); face-internal apply |
| **Pros** | **Authoritative lifecycle and multi-app timeline**; one place for “what did the desktop do”; security-relevant attach/QUIC events; correlation spine (`session`, `face_type`, reasons) |
| **Cons** | Hottest path — journaling every var payload here is a privacy + perf trap (PLAN already: never mirror var payloads to broker logs by default); tempting to dump wire bytes → complects routing with forensics; single global file needs careful multi-writer design |
| **Best for** | G1 lifecycle bugs, multi-app story, security review (`../doc/network.md`), join key for app+face journals |

**Verdict:** **Broker records lifecycle / topology, not payload streams — by default.** Optional later: broker `session_trace` for replace/take/attach with **no var values**.

### D. All three?

| Approach | When |
|----------|------|
| **App only** | Demo Phase 4, single-app acme, app replay — **start here** |
| **App + broker meta** | Correlate `session`/`face_type`/replace without payload in broker |
| **App + face** | Visual playback and “empty widget” forensics |
| **All three, one merged timeline** | Post-hoc tool joins on `(session, sid, seq_or_t)` — **readers** merge; writers stay independent |

**Principle:** *Writers are seat-local and dumb; readers are smart and optional.* Do not build a broker fan-in recorder in v0.

**Recommendation (staged):**

1. **v0 (demo):** `libfacade-bind` only — JSONL, opt-in, both directions + lifecycle.  
2. **v1:** optional broker **meta** lines (attach/replace/ready reasons, face_type) — no payloads.  
3. **v2:** optional `libfacade-face` journal for apply/gesture — same envelope, `role:"face"`.  
4. **v2+:** offline merge tool + advisor readers.

---

## Why bind-first is an assumption worth stating

We assume **`libfacade-bind` is best** because:

- Phase 4 success criteria are about **app** re-push and **acme** sessions.  
- Bind already has choke points: `fire_surface_ready`, closed notify, `send_signal_to`, `send_var_to`, inbound signal/var dispatch, `facade_bind_reload`.  
- Journal can stay **out of the wire protocol** (no new opcodes).  
- Privacy boundary matches “app journal” in `../PLAN.md`.

It is an **assumption**, not a law. It fails when:

- The bug is “face never applied a var that bind sent” → need face seat.  
- The bug is “broker spawned wrong face / stuck REPLACING” → need broker meta.  
- The bug is multi-app (“groucho switch broke countdown”) → need broker spine + per-app files.

Community should confirm: **demo ships bind-only; architecture stays multi-seat-capable (envelope `role`, `session`, `sid`).**

---

## Recording design (v0 — bind seat)

### Switch (default off)

| Control | Scope | Semantics |
|---------|--------|-----------|
| `FACADE_JOURNAL` env at process start | That process | Unset/empty → off. `1` / `on` → on (default path). Optional absolute path override later. |
| acme `{"cmd":"record","on":true\|false}` | That acme `facade_bind_t` only | Same flag under the hood; reply includes `path` when on. |

No facaded config key in v0. No journal for faces/ctl in v0. Turning **on** opens the file; turning **off** flushes and closes. Failure to open: warn once via `facade_log`, disable journal, **never fail** the bind call.

### Filename

```
$FACADE_HOME/journal/<app_name>-<pid>.jsonl
```

- Dir `journal/` mode `0700`; file `0600`; `O_APPEND|O_CREAT|O_WRONLY`.  
- `app_name` = name from `facade_bind_hello` (stable, greppable).  
- `pid` = one file per run (no cross-run merge, no rotation in v0).  
- Not broker `app_identity` (`name=hash8`) in the path — bind does not compute it; optional field on lines if known later.

### Format — one JSON object per line

Append-only UTF-8, `\n`-terminated. Compact keys.

**Envelope (every line):**

```json
{"v":1,"seq":17,"t":"2026-12-15T12:34:56.789Z","role":"app","ev":"ready","session":1,"sid":1,"app":"facade-acme","pid":1234}
```

| Field | Always | Meaning |
|-------|--------|---------|
| `v` | yes | Schema version (start **1**) |
| `seq` | yes | Monotonic per file from 1 (ordering; timestamps alone are not enough) |
| `t` | yes | UTC ISO-8601 with milliseconds |
| `role` | yes | `"app"` \| `"face"` \| `"broker"` (future seats share envelope) |
| `ev` | yes | Event type |
| `session` | when known | Topology A session id |
| `sid` | when known | Per-session surface index |
| `app` | if known | hello app_name |
| `pid` | yes | Writer process |

**Why `seq` + `session`/`sid`:** playback and multi-surface join keys; ms timestamps collide; surface without session is ambiguous across sessions.

### Events (v0 bind)

| `ev` | Choke point | Extra fields |
|------|-------------|--------------|
| `meta` | journal enable; `load` / `reload` / register | `on`, `path`; `bp` (capped) or `bp_path` + `bp_sha256`; optional `face_hint` if app knows |
| `ready` | after list add + reloading clear | `reason` (string name if available) |
| `closed` | was-known closed, not reloading | `reason`, `remaining`, optional `text` |
| `sig_out` | `facade_bind_send_signal_to` | `name`, `type`, `val`, `ok` |
| `sig_in` | inbound signal to app | `name`, `type`, `val` |
| `var_out` | `facade_bind_send_var_to` | `name`, `type`, `val`, `ok` |
| `var_in` | inbound var | `name`, `type`, `val` |
| `reload` | `facade_bind_reload` entry | `bytes` (length only; full bp on `meta`) |
| `disconnected` | bind disconnect callback | optional `reason` |
| `face_crashed` | face-crashed callback | optional |
| `journal` | enable/disable | `on`, `path` |

**Values:** `type` short tags `"s"|"i"|"f"|"b"|"n"`; `val` JSON-safe; strings capped (e.g. 256) with `"trunc":true`. **Payloads allowed in the app journal** (0600, off by default) — that is the point for playback — but **never** copy them into broker/facade logs by default.

**Example:**

```json
{"v":1,"seq":1,"t":"2026-12-15T12:34:56.700Z","role":"app","ev":"meta","app":"facade-acme","pid":1234,"on":true,"path":"/home/u/.facade/journal/facade-acme-1234.jsonl"}
{"v":1,"seq":2,"t":"2026-12-15T12:34:56.789Z","role":"app","ev":"ready","session":1,"sid":1,"reason":"NONE","app":"facade-acme","pid":1234}
{"v":1,"seq":3,"t":"2026-12-15T12:34:57.101Z","role":"app","ev":"var_out","session":1,"sid":1,"name":"title","type":"s","val":"Hello","ok":true,"app":"facade-acme","pid":1234}
{"v":1,"seq":4,"t":"2026-12-15T12:34:57.400Z","role":"app","ev":"sig_in","session":1,"sid":1,"name":"quit","type":"n","val":null,"app":"facade-acme","pid":1234}
```

### What is not logged (v0)

- Broker/face daemon log lines  
- Blueprint full text on every event (only `meta` / cap)  
- Cross-app admin traffic  
- Face pixel buffers  
- Anything while off (no hidden ring waiting to flush)

### Playback adequacy (honest)

| Goal | Bind-only v0 |
|------|----------------|
| Debug order/values, blank-after-swap | **Yes** (with `seq`, reasons, both directions) |
| App replay (inputs → same outputs) | **Yes if** `meta` has blueprint |
| Face replay (outputs → same UI) | **Yes if** blueprint + later `role:face` or known face_hint |
| Broker/face timing races | **No** — need broker meta / face seat |
| Multi-app joined story | **No** — need broker spine + merge tool |
| Bit-exact pixels | **No** — out of scope |

**Minimum to claim “debug + playback ready” on one bind process:** `seq`, `session`/`sid`, `meta` with bp, `ready`/`closed`, both directions with `ok`, `disconnected`/`face_crashed`.

### Layering (no complecting)

```
acme {"cmd":"record"}     →  thin enable/disable + path in reply
libfacade-bind journal.c  →  open/append/close + choke-point hooks
libfacade-face / broker   →  untouched in v0
readers (grep, playback, advisor) → optional, later, pure functions on JSONL
```

Suggested public API (v0):

```c
FACADE_API int         facade_bind_journal(facade_bind_t *b, int on);
FACADE_API const char *facade_bind_journal_path(const facade_bind_t *b); /* NULL if off */
```

Env bootstrap at connect/hello so normal apps need no new calls.

### Success criteria (ties to `../PLAN.md` Phase 4)

1. Default off: no `journal/` file for normal apps; lifecycle **20/20** green.  
2. `FACADE_JOURNAL=1` + app → `0600` file with greppable `ready` / `var_out` / `sig_in`.  
3. acme `record` on/off controls that process only; reply carries `path`.  
4. One acme session greppable for `"ev":"ready"` without reading broker logs.  
5. FACE_SWAP path shows `ready` reason + subsequent `var_out` (demo-killer evidence).

---

## Advisor sketch (G3) — after v0 exists

Not a widget. A **reader** (CLI or acme command later) over one or more journals:

| Signal type | Example nudge | Evidence |
|-------------|----------------|----------|
| Missing re-push | “`ready` reason=`FACE_SWAP` at seq=N; no `var_out` for bound names before next `sig_in`” | `ready` + var cache names + outbound gap |
| Dead control | “`sig_in` `save` at seq=M but no `var_out`/ack for 2s” | inbound without outbound |
| Lifecycle smell | “double take busy / replace pending > deadline” | needs **broker meta** (v1) |
| Privacy | “journal contains `val` for `password` — file is 0600; consider name-only mode” | field policy |

**Better than Clippy** (working definition for community debate):

1. **Cite the line** (`seq`), not a vague best practice.  
2. **One nudge per real gap**, not a tooltip on every token.  
3. **Protocol-aware** (reasons, swap, reload) not just “null check”.  
4. **Offline first** — same text on a file from last week.  
5. **User/agent dismissible** without editing app source.  
6. **No requirement** to ship journal to a cloud; local files stay local.

Open: advisor as `polyglot` subcommand, acme `{"cmd":"advise"}`, or separate `facade-advisor` binary — **discuss before building**.

---

## Privacy and security

- **Off by default**; explicit env or `record`.  
- **`0600` / dir `0700`** under `$FACADE_HOME/journal/`.  
- App journals **may** hold var/signal payloads (needed for playback); they are **not** mirrored to `facade_log` or broker by default.  
- Broker meta (v1): lifecycle only — **no payload dump**.  
- QUIC/remote: journal is still **local to the machine that runs the seat**; do not ship journals over the wire in v0.  
- Advisor must not become a covert exfil path — default read-local.  
- Related: `../doc/network.md` (auth), `sniffing.md` (wire observation — different tool, do not merge).

---

## Relationship to existing pieces

| Piece | Relation |
|-------|----------|
| `facade_log` / `~/.facade/log/` | Ops text logs; journal is structured session JSONL |
| acme `signals` ring | In-memory drain for assertions; journal is durable file; `record` ≠ `signals clear` |
| `sniffing.md` | Wire-level observation; journal is seat-level semantics |
| `../doc/writing_states.md` | State machine docs; journal logs occurrences, does not redefine SM |
| systemd journal | Captures stdout of services; not a substitute (no `seq`/bp schema) |
| `../PLAN.md` Phase 4 | Thin demo subset of this design |

---

## Staged delivery

| Stage | What | Depends |
|-------|------|---------|
| **v0** | Bind journal: env + acme `record`, JSONL, both directions, `meta`/`ready`/`closed`/disconnect | PLAN Phase 4 |
| **v0.1** | Playback reader (replay app inputs or dump timeline); greppable demo evidence | v0 |
| **v1** | Broker **meta** (attach/replace/face_type/session) — no payloads; join key | v0 + `../doc/network.md` demo needs |
| **v2** | Face seat journal (`role:face`, apply/gesture) | demand for visual playback |
| **v2+** | Merge tool; advisor readers; optional live tail | stable schema `v:1` |

Do not block the remote demo on v1/v2 (`../PLAN.md`: remote spine independent of platform extras).

---

## Community discussion — please weigh in

This section is the point of the doc. Answer in PR/comments or a thread; update this file when decisions land.

### Placement

1. Is **bind-first** the right v0, or should broker meta ship in parallel so multi-app stories are never blind?  
2. Should **face** journals be first-class early (visual bugs are common) or stay “when someone needs playback”?  
3. One merged file per session (broker fan-in) vs **seat-local files + join keys** — confirm seat-local for privacy/perf?  
4. Is `facade-ctl` (face seat, headless) in-scope for `role:face` v2, or always separate?

### Schema

5. Freeze short `type` tags (`s/i/f/b/n`) vs long names?  
6. Cap on `val` (256?) and on `meta.bp` (inline vs path+sha256)?  
7. Name-only mode (`"val":null` + `"val_name":true`) as a **privacy preset** for shared demos?  
8. Keep `role` in v0 envelope even with only `app` writers (forward-compatible)?

### Switching

9. Is env + acme `record` enough, or do we want a **per-app config** (`journal = on`) under `$FACADE_HOME`?  
10. Should `tools/demo.sh` / golden path always set `FACADE_JOURNAL=1` for the demo branch?

### Advisor

11. Where should advice live: offline CLI, acme command, or separate binary?  
12. What is “much better than Clippy” in **one sentence** you would put on the box?  
13. Dismissal/feedback loop: does the journal record `advise_dismiss` events (meta-noise) or stay pure I/O?

### Out of scope confirm

14. Agree pixel recording and multi-user audit are **non-goals** for this track?  
15. Agree broker never writes var payloads to its own log as part of “journal”?

---

## Open questions (summary)

- Exact cap and truncation flags  
- Whether `hello`/`register` get first-class `ev` or only `meta`  
- Face type in bind (usually unknown) — who stamps `face_hint` (acme? broker meta?)  
- Schema evolution: bump `v` vs additive optional fields only  
- Test home: `test/journal/` with `tmp/` + `log/` per repo conventions  

---

## Done when (this design doc)

- [ ] Community answers on placement (bind vs +broker vs +face) recorded above  
- [ ] Schema `v:1` fields frozen enough to implement v0 without rework  
- [ ] `../PLAN.md` Phase 4 journal bullet points at this file  
- [ ] Explicit non-goals agreed (no pixel VNC, no default payload in broker log)  

## Implementation checklist (when approved — not yet)

- [ ] `facade/src/bind/journal.c` + internal header; hooks at choke points only  
- [ ] `facade_bind_journal` / `facade_bind_journal_path` (`FACADE_API`)  
- [ ] Env bootstrap; acme `{"cmd":"record"}` + docs in `facade_acme.md` / `ai-acme-advice.md`  
- [ ] Dir create `0700`, file `0600`; off by default  
- [ ] lifecycle **20/20** with journal off; optional test with env on  
- [ ] Demo: one greppable acme session under `test/facade_acme/tmp/` or `$FACADE_HOME/journal/`  
- [ ] No `facade/spec/**` edits; C99; no commit unless asked  
