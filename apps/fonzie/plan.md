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
  plan.md             # this
  README.md           # human build/run
  main.c              # Entry: connect, register, poll, handle signals
  fonzie.face         # main UI layout
  fonzie-info.face    # second surface (font detail)
  en.i18n             # strings
  Makefile            # build + install → ~/bin/fonzie
```

## XDG

- Config: `~/.config/fonzie/font_dirs` — user font directories (one per line)
- Cache: `~/.cache/fonzie/fonts.cache` (font list, 24h TTL)
- Cache: `~/.cache/fonzie/font_previews/` — preview PNGs (sanitized filenames)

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

Open (not blocking):
- [ ] per-face / per-app font overrides (store schema ready; fonzie writes globals only)
- [ ] wire `test/fonzie/` into `tools/test.sh`
