# facade-wiz — first-boot setup wizard

## What is this?

Interactive **optional** wizard for new users. Runs under **squiz** (in-process
broker) against the real `$FACADE_HOME` — **no facaded, no systemd, no
`[prefs] admin` required**. Batch truth stays in `tools/setup.sh`.

## Split (many writers, one home)

| Layer | Role |
|-------|------|
| `tools/setup.sh` | **Always safe:** dirs, create-if-missing config, empty DB, font_types seed, face seed, libs/systemd. Idempotent, no UI. |
| **facade-wiz** (this app) | **Optional choices:** ensure setup ran, pick default face, language pack, font_size, style file, pin blueprints → write config/DB the same way setup does → exit. |
| groucho / fonzie | **Ongoing admin** after facaded is up (never first-boot-only). |

squiz owns only the **bootstrap UI host** (parse/spawn/var bridge). This app
must not grow a second setup stack: reuse `tools/setup.sh` for bootstrap and
the same file/DB write patterns for deltas.

## Files

```
apps/facade-wiz/
  plan.md
  main.c              # bind app: signals → setup/apply → exit
  facade-wiz.face     # wizard blueprint
  Makefile
```

## Run (after build)

```sh
# setup + build first (or let the wizard invoke setup.sh)
tools/setup.sh
make -C apps/facade-wiz
make -C apps/facade-wiz install   # ~/bin/facade-wiz + face into $FACADE_HOME

# no facaded:
squiz -f "$HOME/bin/veneer" \
      -b "$HOME/.facade/apps/facade-wiz/facade-wiz.face" \
      -l "$HOME/bin/facade-wiz"
```

Face path must be an installed renderer (`veneer`, etc.). Wizard exits when
the user finishes or quits; then enable facaded as usual.

## Signals / vars

| Direction | Name | Role |
|-----------|------|------|
| face → app | `rescan_faces` | re-seed faces from `~/bin` (setup path) |
| face → app | `import_i18n` | `tools/i18n.sh import-all` if present |
| face → app | `finish` | apply choices, write config/DB, quit |
| face → app | `quit` | exit without apply (setup still valid) |
| app → face | `status` | status bar text |
| app → face | `face_list` | comma list of face ids for ComboBox |
| app → face | `style_list` | available `styles/facade-kv` basenames |
| app → face | `summary` | what finish will write |

## Apply (finish) — thin writes only

1. Ensure `$FACADE_HOME` exists (run `tools/setup.sh` if config/DB missing).
2. `[face] default` ← selected face id (sed, same as setup first-seed).
3. `[face] font_size` ← entry if valid int.
4. Optional style: record path note in status (full `style_prefs` binding
   stays groucho `CMD_SET_STYLE` once facaded runs — wizard does not invent
   a parallel style DB writer unless already trivial via sqlite3).
5. Faces: INSERT OR IGNORE from `~/bin` (setup list).
6. i18n: only if user clicked import (polyglot via `tools/i18n.sh`).

No systemd enable, no QUIC, no peer config here.

## Non-goals

- Full font_types browser (fonzie / groucho Fonts tab)
- Replacing groucho
- Wizard-only install (setup.sh remains the batch path)
- Spec / wire changes
