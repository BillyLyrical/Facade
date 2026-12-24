# broker_config — Network Policy in the DB

> Status: **Implemented (stages 0–3)** — for the Facade Central Committee
> Date: 2026-12-24
> Related: [`network.md`](../network.md) · [`config.md`](../config.md) ·
> [`demo_peer.md`](../demo_peer.md) ·
> [`../../src/broker/admin/plan.md`](../../src/broker/admin/plan.md) ·
> [`../../src/broker/store/plan.md`](../../src/broker/store/plan.md) ·
> [`window_positioning.md`](window_positioning.md) (same storage class)
>
> **Decision already taken (user, 2026-12-24):** network *policy* lives in the
> **DB**, groucho reads/writes it **through facaded**, facaded is the only
> reader at runtime. Config file stays bootstrap / CLI / secrets.
>
> **No `facade/spec/` edits** until explicitly approved. Wire *docs* live in
> `facade/doc/wire.md` + `admin/plan.md`; opcodes themselves are `wire.h`.

---

## Goal

Make **groucho’s Network tab** a first-class policy admin for multi-host:

1. **View** current network policy (listen, peers, share) without opening
   `~/.facade/config` or the SQLite file.
2. **Edit** that policy only via `CMD_*` → facaded → `broker_config`.
3. **Hot keys** take effect without restart; **cold keys** show a clear
   “restart facaded” affordance.
4. Preserve the security split already frozen in `network.md` /
   `admin/plan.md`:
   - **Admin allowlist** stays **config file only** (never DB).
   - **Secrets** (`quic_psk`, cert paths) stay **file** (never DB).
   - **Share / peer list / listen** are *user operational policy* → DB.

## Non-goals

- No mesh / gossip (`scale.md`), no NAT relay (`dexterity.md`).
- No remote-admin over the peer link (still deny-by-default).
- No moving `[prefs] admin` or `quic_psk` into the DB.
- No face-side network UI; **groucho is the official User policy admin**;
  other 3rd-party admins may follow the same wire.
- No `facade/spec/**` changes in this work.
- No rewriting `tools/setup.sh` / `facade-wiz` first-boot semantics beyond
   “seed the same keys facaded will honor.”

---

## Current reality (as of this note)

| Fact | Where |
|------|--------|
| Network policy is **file-only** | `~/.facade/config` → `config_load()` |
| `[transport]` `quic_listen`, `quic_cert`, `quic_key`, `quic_psk` | `config.h` / `config.c` |
| `[peers]` `peer=` (repeatable), `share=` | same; flattened to `cfg->peers`, `cfg->share` |
| `peer_share_allowed()` reads **`m->config->share`** | `broker/peer.c` |
| `peer_connect_all()` dials **`m->config->peers` at startup** | `broker/peer.c` |
| QUIC listener starts **once** from `m->config->quic_listen` | `broker/facaded.c` |
| `STATE_REFRESH` (0x66) = `config_free` + `config_load(NULL)` | `admin/admin_state.c` |
| DB table **`broker_config (key PRIMARY KEY, value TEXT)`** exists | `store/face.c` |
| Store CRUD **`store_config_get/set`** exists, **unused by network** | `store/face.c` |
| No `CMD_SET_NETWORK` / `STATE_NETWORK` | `wire.h`, admin plan |
| Admin allowlist **config only** | `[prefs] admin`, `config_admin_allowed` |
| Groucho has **no Network tab** yet | `apps/groucho/` |

### Hot vs cold (must not lie in the UI)

| Key | Runtime reader | After policy write |
|-----|----------------|--------------------|
| `share` | `peer_share_allowed()` on every share check | **Hot** once `m->config->share` is updated (or full re-merge) |
| `peer` list | `peer_connect_all()` at **startup** | **Cold** — restart, or a future re-dial (out of v1) |
| `quic_listen` | bind at **startup** | **Cold** — restart |
| `quic_psk` | auth path (file) | **Cold**; **not in DB** |
| `quic_cert` / `quic_key` | TLS material (file) | **Cold**; **not in DB** |

`STATE_REFRESH` today re-reads the **file** only. If policy moves to the DB,
refresh must **merge** DB over file (or become “load effective policy”), or
share edits will silently lose.

---

## Design

### Topology (normative)

```
groucho (is_admin)
   │  CMD_SET_NETWORK / CMD_STATE_NETWORK
   ▼
facaded  admin/
   │
   ├── store_config_set / get   →  broker_config (SQLite)
   ├── apply_policy(m)          →  m->config (share hot; listen/peers cold)
   └── peer_share_allowed()     →  m->config->share   (hot checks)

config file (~/.facade/config)
   ├── bootstrap: quic_*, first peer, [prefs] admin
   ├── secrets:   quic_psk, cert/key paths   (never DB)
   └── CLI overrides (facaded --quic-listen …) still win at process start
```

**Rule (matches `network.md`):** the local broker is the sole policy edge.
Groucho never opens SQLite or the config file. facaded never exposes
`quic_psk` over the wire (view shows “set / unset”, not the value).

### Storage: `broker_config` keys (v1)

Use the **existing** table. No new schema. Namespace keys with `net.` so
they never collide with future geometry / toggles
(`window_positioning.md` already eyeing this table).

| Key | Value | Semantics | Hot? |
|-----|-------|-----------|------|
| `net.share` | `*` \| `app1,app2` \| empty | Share allowlist (empty = deny all) | **Yes** |
| `net.peers` | `quic://h:p,quic://h2:p2` | Outbound peer list (comma = one row) | No (restart) |
| `net.quic_listen` | `quic://host:port` \| empty | Inbound peer listener | No (restart) |
| `net.psk_set` | `1` \| `0` | **Hint only** — true secret stays in file | No |

Optional later (not v1):

| Key | Notes |
|-----|-------|
| `net.redial_secs` | peer redial cadence (today `#define` in `peer.c`) |
| `net.share_mode` | if share ever needs modes beyond list |
| `net.policy_rev` | monotonic int for “did policy change since boot” |

**Delete = unset.** Empty `value` or missing row = “use file default / deny”.
`store_config_set(key, "")` should mean **delete** (or store `''` and treat
`''` as unset consistently — pick one in impl; recommend **delete**).

**Merge rule (effective policy):**

```
effective[key] = broker_config[key]  if row exists
               = config_file[key]     otherwise
```

CLI override at process start (e.g. `--quic-listen`) is applied **after**
merge and is **not** written to DB (process-scoped).

### Wire

Free-ish admin range. Proposed (fits existing `CMD_STATE_*` naming):

| Command | Byte | Direction | Payload | Reply |
|---------|------|-----------|---------|-------|
| `CMD_SET_NETWORK` | `0x5B` | app→broker | `[key:u16str][value:u16str]` | `STATE_ACK` |
| `CMD_STATE_NETWORK` | `0x6E` | app→broker | empty | `[count][{key}{value}{hot:u8}{source:u8}]...` |

`source`: `0`=unset, `1`=DB, `2`=file (effective view).  
`hot`: `1` if a write applies without restart.

Empty `value` on `CMD_SET_NETWORK` = **clear that key** (fall back to file).

**Reuse over invent:** if the Committee prefers no new opcodes, a generic
`CMD_CONFIG_KV` / `STATE_CONFIG_KV` (restricted key prefix `net.`) is the
same shape; `SET_NETWORK` is clearer for allowlisting and docs. **Prefer
explicit `SET_NETWORK`.**

`CMD_COUNT` is `0x73`; `0x5B` and `0x6E` are free in `wire.h` today.

### Apply path inside facaded

On successful `CMD_SET_NETWORK` (and on `STATE_REFRESH`):

1. `store_config_set` / `store_config_get` (or delete).
2. Rebuild **effective** policy into `m->config` fields that peer code reads
   (`share`, `peers`, `quic_listen`).
3. If `share` changed → hot (existing `peer_share_allowed` sees new value).
4. If `peers` or `quic_listen` changed → ACK `ok=1` with msg
   `"saved — restart facaded to apply"`. Do **not** pretend to rebind.
5. Never write secrets from wire into DB.

`STATE_REFRESH` must call the **same** merge, not only `config_load()`.
Otherwise DB share edits are clobbered by the next refresh (today’s
behaviour would revert to file).

### Security

| Item | Rule |
|------|------|
| Admin allowlist | **Config file only** — never `broker_config` |
| `quic_psk`, cert/key | **File only**; UI shows set/unset |
| `CMD_SET_NETWORK` | Admin only (`is_admin` + allowlist); peer sessions never |
| Values | No execution; opaque strings. Validate `quic://` / comma lists in facaded |
| Empty `share` | Deny all (current `peer_share_allowed`) |
| Non-loopback `quic_listen` + empty psk | Keep **refuse listener** rule from `broker/plan.md` |

### Validation (facaded, not groucho)

- `net.share`: `*` or comma-separated `[A-Za-z0-9_@=.-]+` tokens; reject spaces
  inside a token; trim.
- `net.peers`: each token `quic://host:port` (URI check light-weight); reject
  otherwise ACK fail.
- `net.quic_listen`: `quic://host:port` or empty.
- Unknown `net.*` key → ACK `ok=0`.
- Keys **not** starting `net.` on `SET_NETWORK` → ACK `ok=0` (narrow surface).

---

## groucho — Network tab (UI)

New tab after **Fonts** (policy admin order: faces → language → fonts →
**network** → apps…).

```
Network
  Listen   [ quic://… ]          (restart)
  Peers    [ quic://A:4433, … ]  (restart)
  Share    [ * | hello,groucho ] (hot)
  PSK      set | unset           (from config via STATE; no value)
  [ Apply ] [ Reload ] [ Restart facaded ]
  StatusBar: “share applied” / “listen saved — restart facaded”
```

| Signal | Action |
|--------|--------|
| `net_listen` / `net_peers` / `net_share` | Entry onchange capture |
| `net_apply` | `CMD_SET_NETWORK` for each dirty key; then optional `CMD_STATE_REFRESH` |
| `net_reload` | `CMD_STATE_NETWORK` |
| `net_restart_hint` | status only (groucho does not systemctl unless user later wants it) |

**Do not** let groucho write `~/.facade/config`. Ever.

Parallel arrays / picks follow the same ComboBox contract as other tabs if we
ever turn peer rows into a list; v1 is three Entries + labels.

---

## Staged delivery

### Stage 0 — Spec the keys (docs only)

- [x] This document reviewed / Committee nod. (user: implement — 2026-12-24)
- [x] Freeze key names (`net.share`, `net.peers`, `net.quic_listen`) and
      merge semantics.
- [x] **No code.** No `facade/spec/` touch.

### Stage 1 — Store + wire skeleton (facaded)

- [x] `store_config_get/set` already exist — add **delete** helper if we
      choose delete-on-empty. (`store_config_delete`)
- [x] `wire.h`: `CMD_SET_NETWORK 0x5B`, `CMD_STATE_NETWORK 0x6E`.
- [x] `admin_cmd.c`: `handle_set_network` (validate, store, apply, ACK).
- [x] `admin_state.c`: `handle_state_network` (effective dump + hot/source).
- [x] `STATE_REFRESH` uses the same merge (DB over file).
- [x] Bind API: `facade_bind_cmd_set_network`, `facade_bind_cmd_query_network`.
- [x] Unit / smoke: `test/net_policy/test_net_policy.c` — 41/41 PASS
      (share/peers/listen, clear-on-empty, key allowlist, non-admin,
      STATE_REFRESH merge).

### Stage 2 — Apply semantics (hot/cold)

- [x] `m->config` fields refreshed from effective policy after set/refresh.
      (`net_policy_apply` = file base then DB overlay)
- [x] `share` hot: change visible to `peer_share_allowed` without restart.
- [x] `peers` / `quic_listen`: ACK mentions restart; **no** silent rebind.
- [x] Deny-by-default checks preserved (empty share, empty psk + peers).

### Stage 3 — groucho Network tab

- [x] Face tab + signals + `CMD_SET_NETWORK` / `CMD_STATE_NETWORK`.
- [x] Show hot vs cold honestly (`share` hot; listen/peers “restart”).
- [x] PSK set/unset from file-backed hint only (no value on the wire).
- [x] Docs: `apps/groucho/plan.md` pick table + tab table.

### Stage 4 — Bootstrap alignment (optional)

- [x] `tools/setup.sh` / `facade-wiz`: **leave `net.*` absent** (file only).
      No setup.sh change required.
- [ ] `config.md` / `network.md` one-paragraph pointer to this model.
- [x] `admin/plan.md` wire table row updates. (DECLARE_* rows left stale —
      they are a separate cleanup.)

### Stage 5 — Hardening / later

- [ ] Future: live re-dial / rebind without restart (out of v1).
- [ ] Future: per-peer share (today share is app-name list only).
- [ ] Audit: `broker_config` key dump for non-`net.` consumers
      (`remember_geometry` etc.) stays namespaced.

---

## Tests (target)

| Case | Expect |
|------|--------|
| SET `net.share=hello` then share session `hello` | allowed without restart |
| SET `net.share=hello` then share `other` | denied |
| SET `net.share=` (clear) | deny all (file default or empty) |
| SET `net.peers=quic://127.0.0.1:4433` | ACK “restart to apply”; DB row present |
| SET `net.quic_listen=` | ACK restart note |
| SET `admin=evil` / `quic_psk=…` via SET_NETWORK | ACK fail (not `net.`) |
| STATE_NETWORK after SET | key/value/hot/source match |
| STATE_REFRESH after DB SET | share still DB value (merge works) |
| Non-admin SET_NETWORK | ACK “not admin” |
| Peer session SET_NETWORK | denied |

Harness: `tools/test_harness.sh` home `test/tmp/.facade`. Scratch under
`_tmp/`. Named-test logs under `test/NAME/log/`. Wipe `~/.facade/log/` before
live tests.

---

## Open questions for the Committee

1. **Opcode shape:** `CMD_SET_NETWORK` (recommended) vs generic KV with
   `net.` prefix only?
2. **Clear semantics:** delete row vs store empty string? (recommend delete)
3. **STATE_NETWORK keys:** dump only `net.*`, or also report file-only hints
   (`psk_set`)? (recommend include `net.psk_set` as hint)
4. **Restart UX:** groucho status text only (v1) vs a “Restart facaded”
   button that calls `systemctl --user restart facaded` (needs care —
   kills groucho’s own connection).
5. **Multi-host Stage C:** should `net.*` be **per-host** only (yes — each
   facaded’s own DB) and never synced over the peer link (yes)?

---

## Why this is not complected

| Concern | Home |
|---------|------|
| Transport secrets | config file |
| Who may admin | config `[prefs] admin` |
| What may be shared / who we peer / listen | **DB `broker_config` `net.*`** |
| Runtime checks | `peer.c` via `m->config` |
| UI | groucho Network tab (or any admin app) |
| Bootstrap | setup.sh / facade-wiz / CLI |

Each layer has one write path (facaded) and one read path (facaded). No app
touches policy storage. No policy key holds a secret.

---

## Status

- [x] Design intent agreed (user 2026-12-24): **DB via facaded**.
- [ ] Stage 0 key freeze
- [ ] Stage 1 wire + store
- [ ] Stage 2 hot/cold apply
- [ ] Stage 3 groucho tab
- [ ] Stage 4 bootstrap/docs
- [ ] Stage 5 later
