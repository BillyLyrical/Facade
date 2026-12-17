# fonzie

Font picker for the nine standard **Font Types** (sans, serif, mono, display,
small, cursive, led, pixel, system).

## Build / run

```sh
# optional system deps for scan/preview:
#   sudo apt install libfontconfig1-dev libmagickwand-dev

make -C apps/fonzie install
fonzie    # facaded running; admin prefs as configured
```

## What it does

- Lists fonts (fontconfig + user dirs in `~/.config/fonzie/font_dirs`)
- Previews candidates (ImageMagick → PNG cache under `~/.cache/fonzie/`)
- Assigns / resets entries in the `font_types` DB table

Spec for the nine types: [`facade/doc/todo/font_type.md`](../../facade/doc/todo/font_type.md)

Design notes for agents: [`plan.md`](plan.md)
