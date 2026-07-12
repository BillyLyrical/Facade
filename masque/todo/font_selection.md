# fonzie — Font Selection App

> Status: Planning

## Goal

Add a Fonts tab to groucho for browsing, previewing, and assigning fonts
to the 9 standard Font Types.

## Design Decisions

- **Global only** — no per-facade rows in v1. Facade overrides come later.
- **Exact file** — user picks the .ttf/.otf file. Weight/style is in the filename.
- **Preview** — font name + "AaBbCc.." rendered to PNG via ImageMagick.
- **Scanning** — fontconfig for system fonts + user-configured directories.
- **Storage** — `font_types` DB table + `$XDG_CONFIG_HOME/groucho/font_dirs`.

## Font Types

| Type | Purpose |
|------|---------|
| led | Digital displays, 7/14 segment |
| pixel | Bitmap, retro UIs |
| mono | Monospace, code, terminals |
| sans | Clean, modern |
| serif | Formal, documents |
| display | Headlines, titles |
| small | Footnotes, captions |
| cursive | Script, handwriting |
| system | Platform default |

## Flow

```
1. User opens Fonts tab
2. groucho scans: fontconfig (system) + font_dirs (user)
3. Fonts grouped by heuristic into 9 types
4. For each type:
   - Show type name + description
   - Show currently assigned font (from DB)
   - ComboBox to search/select from scanned fonts
   - Preview image (font name + "AaBbCc..")
5. User picks a font for each type
6. User clicks "Apply" → stored in font_types table
7. masqued resolves types to paths via masque_font_resolve()
```

## Font Scanning

### System fonts (fontconfig)

```c
FcPattern *pattern = FcPatternCreate();
FcObjectSet *os = FcObjectSetBuild(FC_FILE, FC_FAMILY, FC_STYLE, NULL);
FcFontSet *fs = FcFontList(NULL, pattern, os);

for (int i = 0; i < fs->nfont; i++) {
    FcChar8 *file = NULL;
    FcChar8 *family = NULL;
    FcChar8 *style = NULL;
    FcPatternGetString(fs->fonts[i], FC_FILE, 0, &file);
    FcPatternGetString(fs->fonts[i], FC_FAMILY, 0, &family);
    FcPatternGetString(fs->fonts[i], FC_STYLE, 0, &style);
    // store: path, family, style
}
```

### User font directories

Stored at `$XDG_CONFIG_HOME/groucho/font_dirs` — one path per line.

```
~/.local/share/fonts
/home/user/custom-fonts
/usr/local/share/fonts
```

groucho scans these directories for `.ttf` and `.otf` files. These are
added to the font list alongside fontconfig results.

### Heuristic grouping

Classify fonts by name patterns:

| Pattern in family/style | Type |
|------------------------|------|
| Mono, Console, Code | mono |
| LCD, LED, Segment | led |
| Pixel, Bitmap, 8x8 | pixel |
| Bold, Display, Headline | display |
| Script, Cursive, Hand | cursive |
| Small, Compact, Thin | small |
| Serif | serif |
| Everything else | sans |

Heuristic is advisory — user overrides via selection.

## Preview Rendering

### Format

```
Font Family Name (Style)
AaBbCcDdEeFfGg 0123456789
```

First line: font family + style in a small size.
Second line: "AaBbCc.." in the actual font at a readable size.

### Implementation

Shell out to ImageMagick:

```bash
convert -size 400x100 xc:white \
  -font /path/to/font.ttf \
  -pointsize 14 -annotate +10+20 "Font Family Name (Regular)" \
  -pointsize 24 -annotate +10+60 "AaBbCcDdEeFf 0123456789" \
  /tmp/font_preview.png
```

### Caching

Store at `$XDG_CACHE_HOME/groucho/font_previews/{md5}.png`.

Invalidate when font file mtime changes. Check mtime before serving
from cache.

## DB Schema

Already defined in `todo/font_type.md`:

```sql
CREATE TABLE font_types (
    facade TEXT,       -- NULL = global default
    theme TEXT,        -- NULL = no theme override
    app TEXT,          -- NULL = no app override
    type TEXT,         -- "led", "mono", "sans", etc.
    font_path TEXT,    -- absolute path to .ttf/.otf
    font_name TEXT,    -- human-readable name
    PRIMARY KEY (facade, theme, app, type)
);
```

v1: only global defaults (facade=NULL, theme=NULL, app=NULL).

## UI — Fonts Tab

### Blueprint structure

```
Box[ text("Fonts") orientation("vertical")
  Label[ text("Font Types — assign a font to each type") ]

  # Font directory management
  Label[ text("Font Directories") ]
  ComboBox[ name("font_dir_list") options("") Var[ bind("font_dir_list") ] ]
  Box[ orientation("horizontal")
    Entry[ name("font_dir_add") placeholder("/path/to/fonts") ]
    Button[ text("Add") onclick("font_dir_add") ]
    Button[ text("Remove") onclick("font_dir_remove") ]
    Button[ text("Rescan") onclick("font_rescan") ]
  ]
  Separator[]

  # Font type list (9 rows)
  ScrolledViewport[
    Box[ orientation("vertical")
      # One row per type:
      Box[ orientation("horizontal")
        Label[ text("sans") width(60) ]          # type name
        Label[ text("Clean, modern") width(200) ] # description
        ComboBox[ name("font_sans") options("") Var[ bind("font_sans") ] ]
        Image[ uri("") width(300) height(60) Var[ bind("preview_sans") ] ]
      ]
      # ... repeat for each type ...
    ]
  ]

  Separator[]
  Box[ orientation("horizontal")
    Button[ text("Apply") onclick("font_apply") ]
    Button[ text("Reset") onclick("font_reset") ]
  ]
]
```

### Signals

| Signal | Action |
|--------|--------|
| `font_dir_add` | Add entry to font_dirs file, rescan |
| `font_dir_remove` | Remove selected dir from font_dirs, rescan |
| `font_rescan` | Re-scan all font directories |
| `font_apply` | Save all type→font mappings to DB |
| `font_reset` | Reload current mappings from DB |

### Variables

| Variable | Type | Description |
|----------|------|-------------|
| `font_dir_list` | string | ComboBox options for font directories |
| `font_sans` | string | ComboBox options for sans fonts |
| `font_mono` | string | ComboBox options for mono fonts |
| ... | ... | One per type |
| `preview_sans` | string | URI to preview PNG for sans |
| `preview_mono` | string | URI to preview PNG for mono |
| ... | ... | One per type |

## Files

```
apps/fonzie/
  main.c                    # Entry: connect, register, poll, handle signals
  fonzie.blueprint          # UI layout (loaded at runtime)
  plan.md
  Makefile

masque/src/masqued/
  font/                     # NEW — font scanning + resolution
    font.h
    font.c
    Makefile

masque/src/masqued/store/
  font.c                    # NEW — font_types DB operations

~/.config/fonzie/
  font_dirs                 # User-configured font directories

~/.cache/fonzie/
  font_previews/            # Cached preview PNGs
```

## Implementation Order

1. **Font scanning** — `font.h/font.c` with fontconfig + directory scan
2. **DB schema** — `store/font.c` with font_types CRUD
3. **Preview rendering** — ImageMagick wrapper
4. **groucho UI** — Fonts tab in blueprint
5. **groucho signals** — handlers for font operations
6. **XDG dirs** — font_dirs file management
7. **Testing** — font scan, preview, DB round-trip

## Future

- Per-facade overrides (expandable rows)
- Font weight/style selection (separate from file pick)
- Font preview in real-time as user scrolls
- Import custom fonts to `~/.local/share/fonts/`
