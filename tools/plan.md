# tools — Repo helpers (shell + small C)

> Spec code-generation lives in `facade/tools/` (perl) — see that plan.md.
> This directory is install/deploy/test helpers plus optional C utilities.

## Scripts

| Tool | Purpose |
|------|---------|
| `setup.sh` | Create `$FACADE_HOME` layout, config, DB seed; **migrate identity dirs** (FNV→SHA-256) |
| `update.sh` | Stop, rebuild, install, restart facaded + faces |
| `deploy.sh` | rsync binaries/libs/tools to a remote host; **ldd-gate** fails loudly on unresolved deps |
| `test.sh` / `test_harness.sh` | Run test suites / isolated facaded+groucho |
| `logs.sh` | Tail logs |
| `i18n.sh` | Import/export language packs |
| `migrate_dirs.sh` | Old `~/.facade/blueprints` → identity-based `apps/` layout |
| `clean.sh` / `demo.sh` | Housekeeping / demo |

## facade-identity (C)

Computes `name=hash[0:8]` from a binary path using
**`facade/src/identity_hash.h`** — same hash as `bp_compute_identity` in the
broker (single source of truth). Replaces `tools/identity.sh`.

```bash
make -C tools                         # build ./tools/facade-identity
./tools/facade-identity ~/bin/groucho # → groucho=4f8bc8c4
make -C tools install                 # optional → ~/bin/facade-identity
```

Most users never run it: facade manages `~/.facade/apps/{identity}/` on
install. App Makefiles call `../../tools/facade-identity` when placing
blueprints under the hashed dir.

**Files:**
- `identity.c` — CLI (`facade-identity`)
- `Makefile` — builds it; `install` is optional

## Rules

- One identity hash: `facade/src/identity_hash.h` only — do not fork algorithms
- Do not put `facade-identity` on the default install path unless requested
- Shell helpers should stay POSIX `sh` unless they already use bash features
- **Binary rpath convention:** `$(FACADE_HOME)/lib` first (deploy target has no
  repo), in-tree `facade/lib` second (dev before `update.sh`). Never bake a
  build-tree-only path — the binary is then unrunnable after deploy. The
  `deploy.sh` ldd-gate is the backstop that catches a violation.
