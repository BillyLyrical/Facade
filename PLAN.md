# PLAN.md — Demo track (remote + LLM UI tools)

**Goal:** Demo that beats X11/VNC for “app on one host, window on my desktop,” with **facade-ctl** and **facade-acme** as first-class LLM UI tools.

**Out of scope for this demo:** dexterity/relay, multi-viewer observer/wheel (unless stage needs the window to stay up), bind Stage 5 (`CMD_RELOAD_BLUEPRINT`) unless reload flickers on stage.

**Constraints:** no `facade/spec/**` edits; no commit/push unless asked; C99; temp/logs under `test/NAME/`; scratch `~/dev/Facade/tmp/`; lifecycle **20/20** stays green.

---

## Phase 0 — Ship hygiene

- Commit the pending set: HANDOFF removal, `facade_ctl`/`facade_acme` `todo/`→`doc/`, `.gitignore`, `ai-ctl-advice.md`, plan/comment fixes.
- Decide push / tag / demo branch; keep a clean tree as baseline.
- **Done when:** `git status` clean (or only intentional WIP); demo ref identified.

## Phase 1 — Plan the demo

- Audience (dev / LLM-agent story), machines (A = app host, B = desktop), network (LAN direct QUIC only).
- Golden path beats: install → facaded A → face on B → ctl `take`/`set`/`signal`/`release` → acme `load`/`reload` → swap face → hand back.
- What “better than X11/VNC” means in numbers (var/signal RTT, resize) — measure once in Phase 2.
- Pick demo UIs: **single-window** unless fltk multi-window lands first; faces = veneer + FLTK (+ dandy smoke).
- Short agent pitch: why ctl/acme beat pixel automation.
- **Done when:** one-page demo script outline (feeds Phase 7); no code required.

## Phase 2 — Remote demo spine

- QUIC: app on A, face on B; PSK; same wire as local (`proxy.md` phases 1–4 already in tree).
- facade-ctl across the wire: `sessions` / `take` / `set` / `signal` / `release`.
- facade-acme across the wire: `load` / `reload` / drive vars + signals.
- Record latency vs local once (Phase 1 bar).
- **Done when:** two-machine (or two-ns) run of the golden path works without debugging mid-demo.

## Phase 3 — Faces for the swap

- **FLTK face** against `../fltk` — second first-class face for swap.
- Smoke **dandy**; keep **veneer** as default.
- Move **rapture** and **cockpit** out of `facade/` (location: separate tree/repo — confirm before move).
- Avoid multi-window demo UIs unless fltk supports them.
- **Done when:** swap veneer ↔ fltk (and dandy if green) on local and over QUIC.

## Phase 4 — LLM tools demo-safe

- facade-ctl suite (from `facade/doc/facade_ctl.md`):
  1. take → set/signal → release → prev face, app never restarts  
  2. take → app QUIT mid-replace  
  3. take → ctl SIGKILL without release → respawn current `face_type`, app survives  
  4. release → user X on restored face  
  5. double TAKE → busy  
- `test/lifecycle` **20/20** after every broker change.
- Close acme success criteria the demo uses (screenshot if shown; multi-window only if used) — `facade/doc/facade_acme.md`.
- **Var replay / blank text after FACE_SWAP** — fix or prove fixed (empty Title after release was observed).
- Niggles: multi-veneer `kill_deadline +20s`, USER_CLOSED → DEAD, TAKE window-down (document batch-drive under one seat).
- **App journal (bind, opt-in)** — demo subset of debug/rollback/advisor:
  - **Default off**; turn on via env (e.g. `FACADE_JOURNAL=…`) and acme `{"cmd":"record","on":true}` (same flag under the hood).
  - **Format:** append-only **JSONL**, one event/line, mode `0600`, under `$FACADE_HOME/journal/` per app (signals, vars, ready/closed + reason). No broker, no face recording.
  - Hooks only at bind choke points (`on_signal`, var send, ready/closed); ~1 small file + acme command. Advisor/rewind = thin readers later (not demo-blocking).
- **Done when:** ctl suite automated or scripted green; lifecycle green; no blank UI on swap; `record` on → greppable JSONL for one acme session.

## Phase 5 — Platform

| Workitem | Notes |
|----------|--------|
| Bindings | Perl, Go, Python → latest bind surface API (`on_surface_ready`, etc.) |
| Thread-safety | **Decision:** harden vs document single-thread + instance-safety; minimal code only after decision |
| Logging + `~/.facade` | Final layout (`log/`, `sock/`, `lib/`, `db/`, config) and which files/levels |
| Identity | **Done:** drop `tools/identity.sh` → `tools/facade-identity` C CLI; **same hash as in-code** (`identity_hash.h`); SHA-256 → 8 hex; `setup.sh` migrates dirs+DB |
| i18n | Exercise translate path end-to-end |
| Install | `tools/update.sh` / install docs from a **clean** machine |
| Docs | **Pass:** fix `ai_intro` / `writing_apps` paths `facaded/`→`broker/`; align `actual_command_flow` with `states.md` (`on_last_surface` removed, `CMD_COUNT` 0x73, FACE_ATTACH 0x28–0x2A); refresh `capture.md` status (0x26/0x27 assigned); rename `serendipities/masqued.md`→`facaded.md`; `quic.md` → `../todo/proxy.md`; **`writing_states.md`: refresh or merge into `states.md`** (paths, surface SM / V4); general stale-link tidy |

**Done when:** each row has a pass/fail note in the demo checklist.

## Phase 6 — Security pass

Checklist (write findings; fix what blocks demo, file the rest):

- Face attach: local UDS, **no peer-cred** — any local client can TAKE; **must not** be the remote trust model.
- QUIC: PSK + deny-by-default allowlist; no bind admin / no ctl `--admin` default path.
- Attach/replace/disconnect races; identity hash change; anything opened this cycle.
- **Done when:** short security notes + blockers fixed or explicitly accepted for demo.

## Phase 7 — Demo packaging

- One golden path script: install → facaded A → face B → ctl drive → acme load → swap → release.
- `tools/demo.sh` extension or `facade/doc/demo_remote.md`.
- Agent-facing pitch (ctl + acme): one screen, commands, “why not xdotool.”
- Final gate: lifecycle 20/20 + ctl suite + remote path on demo branch.
- **Done when:** stranger can follow the doc on two machines.

---

## Suggested order of commits

1. Phase 0 hygiene (docs/HANDOFF/gitignore)  
2. Phase 4 ctl suite + FACE_SWAP var fix + bind journal (local)  
3. Phase 2 remote spine fixes (only what two-host exposes)  
4. Phase 3 fltk + dandy + relocations  
5. Phase 5 platform pieces in independent commits  
6. Phase 6 security fixes  
7. Phase 7 demo script + docs  

Phases 5–6 can interleave once Phase 2 is stable; do not block remote on identity/bindings.

## Risks / tricky bits

- **Remote trust:** local TAKE policy must not leak onto QUIC without auth.
- **Var cache across swap/reload:** app `push_display` / bind replay must cover new face; blank text is a demo-killer.
- **Identity alg change:** breaks existing `~/.facade` / DB rows if not migrated.
- **Thread-safety half-done:** worse than documenting single-threaded if we only fix some paths.
- **Moving rapture/cockpit:** break Makefiles, install scripts, face registry paths in one commit.
- **Two-host demo flakiness:** prefer containers/VMs with fixed IPs over mystery Wi‑Fi.
- **Journal privacy:** app-local only; never log var payloads to broker/facade logs by default; `0600` + off-by-default.

## Definition of demo-done

- [ ] Clean tree, tagged/branched for demo  
- [ ] Written demo plan (Phase 1) matches what is actually run  
- [ ] App on A, face on B; ctl + acme work over QUIC  
- [ ] veneer ↔ fltk swap (dandy smoke OK)  
- [ ] ctl suite + lifecycle 20/20 green  
- [ ] No blank vars after FACE_SWAP on the golden path  
- [ ] Journal: `record` off by default; on → JSONL for acme session  
- [ ] Bindings / i18n / install / logging / identity decisions recorded (even if “document only”)  
- [ ] Security notes reviewed; demo blockers fixed  
- [ ] One-script golden path + short LLM pitch  

## Non-goals (this plan)

- Dexterity / relay / multi-hop  
- Multi-viewer observe, co-drive, full multi-user multi-host productization  
- Bind Stage 5 wire reload (unless Phase 4 finds flicker)  
- Spec season / widget ID work (`facade/spec/` chair-owned)  
