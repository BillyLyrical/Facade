# fonzie — Font Selection App

## What is this?

fonzie is a facade admin app for browsing, previewing, and assigning fonts
to the 9 standard Font Types defined in `facade/doc/todo/font_type.md`.

## Architecture

```
fonzie ──BIND──▶ facaded ──admin/──▶ store (DB: font_types)
                   │
                   ├── font scan (fontconfig + user dirs)
                   ├── preview render (ImageMagick)
                   └── signal/var: face ↔ fonzie (via handoff)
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
- [x] Blueprint with 9 type ComboBoxes
- [x] Font directory add/remove
- [x] Store font_types DB schema
- [x] Store set/get/remove operations
- [x] Basic signal handling

v0.2:
- [x] Font scanning via fontconfig
- [x] Preview rendering via ImageMagick (MagickWand C API)
- [x] Apply/reset from DB
- [x] XDG cache (`~/.cache/fonzie/fonts.cache`, 24h TTL)
- [x] 128 fonts/type cap (prevents X11 flood over ssh -X)
- [x] Preview image cache (`~/.cache/fonzie/font_previews/`, sanitized filenames)
