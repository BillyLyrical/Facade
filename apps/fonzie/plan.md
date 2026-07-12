# fonzie — Font Selection App

## What is this?

fonzie is a masque admin app for browsing, previewing, and assigning fonts
to the 9 standard Font Types defined in `todo/font_type.md`.

## Architecture

```
fonzie ──BIND──▶ masqued ──admin/──▶ store (DB: font_types)
                   │
                   ├── font scan (fontconfig + user dirs)
                   ├── preview render (ImageMagick)
                   └── signal/var: facade ↔ fonzie (via handoff)
```

## Font Types

| Type | Purpose |
|------|---------|
| sans | Clean, modern |
| serif | Formal, documents |
| mono | Monospace, code |
| display | Headlines, titles |
| small | Footnotes, captions |
| cursive | Script, handwriting |
| led | Digital displays |
| pixel | Bitmap, retro |
| system | Platform default |

## Files

```
apps/fonzie/
  plan.md
  main.c              # Entry: connect, register, poll, handle signals
  fonzie.blueprint    # UI layout
  Makefile
```

## XDG

- Config: `~/.config/fonzie/font_dirs` — user font directories (one per line)
- Cache: `~/.cache/fonzie/font_previews/` — preview PNGs (future)

## Status

v0.1:
- [ ] Blueprint with 9 type ComboBoxes
- [ ] Font directory add/remove
- [ ] Store font_types DB schema
- [ ] Store set/get/remove operations
- [ ] Basic signal handling

v0.2 (planned):
- [ ] Font scanning via fontconfig
- [ ] Preview rendering via ImageMagick
- [ ] Apply/reset from DB
