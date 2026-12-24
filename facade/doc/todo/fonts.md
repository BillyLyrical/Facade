# Fonts — Types, Resolution, Selection

> Status: Proposal — resolution semantics settled; assignment path = fonzie
> Date: 2026-07-12 (revised; merged from font_type.md + font_selection.md)

## Principle

Blueprints reference Font Types via `font("type_name")` — abstract, portable.
facaded ranks DB rows to a resolved path; faces honor the type however they
can (libfacade_font, CSS stack, terminal default). Users assign fonts through
fonzie/groucho at runtime. Blueprints stay portable — no hardcoded paths,
no system-specific font names.

The hard problem is not the schema (that exists). It is: **find the local
fonts on a live system and get the user to pick nine at sane sizes.**
libfacade_font specializes in exactly that.

## Font Types

Nine standard types. Blueprints should only use these — custom types won't
port to other systems. All nine are real categories; the user assigns an
actual font to each.

| Type | Purpose | Example fonts |
|------|---------|---------------|
| `led` | Digital displays, 7/14 segment | Px ToshibaLCD 8x8 |
| `pixel` | Bitmap, retro UIs | Px ATI 8x8, Px TandyOld |
| `mono` | Monospace, code, terminals | Liberation Mono, DejaVu Sans Mono |
| `sans` | Clean, modern | Liberation Sans, Noto Sans |
| `serif` | Formal, documents | Liberation Serif, Noto Serif |
| `display` | Display fonts — headlines, titles | Noto Sans Display, Liberation Sans Bold |
| `small` | Fonts that render ok at small scale | compact sans variants |
| `cursive` | Script, handwriting | Comic Neue, Dancing Script |
| `system` | Platform default | OS default font |

Types are a fixed contract. The DB doesn't enforce the list, but blueprints
that reference non-standard Types won't resolve on systems without that mapping.

Sizing is not per-type business: groucho carries a global +/- font size
control as the escape hatch. A type picks a *family*; the user scales globally.

## DB Schema — already shipping

`font_types` exists in `src/broker/store/font.c`, exactly this shape:

```sql
CREATE TABLE font_types (
    face TEXT,       -- NULL = global default, or "flintlock", "veneer", etc.
    theme TEXT,      -- NULL = no theme override, or theme name
    app TEXT,        -- NULL = no app override, or app identity
    type TEXT,       -- "led", "mono", "sans", etc. (Font Type)
    font_path TEXT,  -- absolute path to installed .ttf/.otf file
    font_name TEXT,  -- human-readable name (for display in groucho)
    PRIMARY KEY (face, theme, app, type)
)
```

Write path ships: `CMD_SET_FONT` (0x51) → `handle_set_font` → `store_font_set`,
plus bind API (`facade_bind_cmd_set_font`, `facade_bind_cmd_query_fonts`) and
the `CMD_STATE_FONTS` dump.

**Known trap:** SQLite treats NULLs as distinct in PRIMARY KEYs, so
`INSERT OR REPLACE` with a NULL face does not dedupe — duplicate global rows
accumulate silently. Fix before anything reads: store `''` for wildcard
instead of NULL, and normalize writes through one upsert path.

## Resolution — settled semantics

All DB rows are user-defined. Ranking is dimension priority, not specificity
count: **App > Theme > Face > Global.** Any row that specifies `app` beats a
row that doesn't; among those, `theme`; then `face`; all-wildcard last.

```sql
SELECT font_path FROM font_types
WHERE type = ?
  AND (? = '' OR face   IN ('', ?))
  AND (? = '' OR theme  IN ('', ?))
  AND (? = '' OR app    IN ('', ?))
ORDER BY (app   IS NOT NULL) DESC,
         (theme IS NOT NULL) DESC,
         (face  IS NOT NULL) DESC
LIMIT 1
```

One row wins, deterministic, no ladder gaps. Full order:

1. DB match by the ranking above → return path
2. No DB match → system fallback table below
3. Still nothing → NULL; face uses its own built-in default

### System fallbacks (only when DB has no row)

Applied face-side by libfacade_font — facaded never consults fontconfig.

| Type | Fallback |
|------|----------|
| `led` | First Px_* font found via fontconfig, or NULL |
| `pixel` | First Px_* font found via fontconfig, or NULL |
| `mono` | `monospace` (fontconfig generic) |
| `sans` | `sans-serif` (fontconfig generic) |
| `serif` | `serif` (fontconfig generic) |
| `display` | `sans-serif` bold |
| `small` | `sans-serif` at reduced size |
| `cursive` | `cursive` (fontconfig generic) |
| `system` | Platform default |

## libfacade_font

The font brain — lives in the **face layer**, beside libfacade-face. Not
linked into facaded: facaded stays SQL-only (ranking query, `CMD_SET_FONT`,
`STATE_FONTS`) and never touches fontconfig or freetype. Stability by
layering — the unstable broker owns no font code.

Consumers: **faces** that render bitmaps themselves, and **fonzie**
(scan/preview/persist picks). Both link the same library in their own
processes.

### Specialization

1. **Discovery** — fontconfig scan of the live system. This is the answer to
   "how does install find the fonts on a mature system?" It doesn't; nobody
   hardcodes paths. fontconfig already aggregates every configured directory
   (`/usr/share/fonts`, `~/.local/share/fonts`, NFS mounts, whatever the admin
   dropped there last week). Ask at runtime and get the truth for that machine.

2. **Fallback resolution** — when facaded's DB ranking returns no path, the
   library answers locally from the fallback table (fontconfig generics,
   Px_* scan for led/pixel). fontconfig never enters facaded.

3. **Load + cache in-process** — freetype face handles keyed by path; second
   load of the same file is free. Cache lives in the calling process only.

4. **Preview render** — rasterize a sample string ("the quick brown fox...")
   to a bitmap so fonzie can show what each candidate actually looks like
   before the user commits.

### Serving: rejected, deliberately

libfacade_font does NOT serve fonts across processes (no daemon, no shm
handles). The OS already serves them: font files are mmap'd through the page
cache, so two faces loading the same .ttf share physical pages for free.
What can't be shared — rasterized glyph caches — is per-process anyway,
because rendering happens inside each face's own window. A serving layer
would add a stateful component and invalidation rules (file replaced? user
re-picked?) to buy ~zero. If memory pain ever shows up (many faces × big CJK
fonts), the fix is mmap discipline inside the library — free now, no
architecture needed later.

### API sketch

```c
/* Discovery: scan installed fonts via fontconfig */
typedef struct {
    char path[512];
    char name[256];
    char family[128];
} facade_font_info_t;

int  facade_font_scan(facade_font_info_t *out, int max);

/* Fallback: type → local fontconfig answer (used when no DB path) */
const char *facade_font_fallback(const char *type);

/* Load/cache in-process; returns cached handle for this process */
int  facade_font_load(const char *path);

/* Preview: rasterize sample text to bitmap (fonzie-local) */
int  facade_font_preview(const char *path, const char *text, int px,
                         unsigned char **bmp);
```

### Dependencies

fontconfig (discovery/fallback) + freetype2 (load/render). Both present on
the system; no SDL_ttf needed. Nothing else.

### Face adoption — opt-in, not mandatory

The type contract lives in the blueprint; *how* a type is honored is the
face's business:

| Face kind | Honors types via |
|-----------|------------------|
| Bitmap faces (flintlock, veneer...) | libfacade_font — load resolved path, else local fallback |
| Dandy / web faces | CSS font stacks (`mono` → `monospace`, ...); user's browser config wins |
| TUI faces | Terminal's own fonts; type is a hint at most |

A face that doesn't link libfacade_font simply ignores the path and maps the
type name to its native mechanism. The stylesheet carries "type + optional
resolved path" so every face kind gets what it can use. Dandy users who
prefer their browser's configured fonts are first-class, not an edge case.

## Assignment UX — fonzie is the path

On a mature system there is no install-time shortcut: fonts live wherever the
admin put them, and assignment is ongoing admin work, like `style_prefs` via
groucho. `install.md` already says it — full type assignment is fonzie/groucho.

```
fonzie ──libfacade_font scan (local, no wire)──▶ installed fonts
user browses, previews ("quick brown fox"), picks per type + scope
fonzie ──CMD_SET_FONT(type, scope, path)──▶ facaded ──▶ DB
```

Discovery and preview never touch the wire — fonzie runs on the seat, same
machine as the fonts. The only admin command is the persist.

Heuristic grouping is advisory presentation only — user overrides:

| Pattern in font name | Likely Type |
|---------------------|-------------|
| `Mono`, `Console`, `Code` | mono |
| `LCD`, `LED`, `Segment` | led |
| `Pixel`, `Bitmap`, `8x8` | pixel |
| `Bold`, `Display`, `Headline` | display |
| `Script`, `Cursive`, `Hand` | cursive |
| Everything else | sans or serif |

install.sh / facade-wiz seed nothing (or trivially little) — that is demo
convenience, not the mature-system story. The nine picks happen in fonzie,
once, with previews, at sane sizes; groucho's global +/- size covers the rest.

## Wire gaps to close

1. **`CMD_SET_FONT` scope fields** — payload carries only type/path/name today;
   `handle_set_font` hardcodes `(NULL, NULL, NULL)`. Add face/theme/app so
   fonzie can assign per-face and per-app.
2. **Read path is dead** — nothing calls `store_font_get`; resolution lands
   when stylesheet build asks for it (below).
3. **NULL-PK normalization** — see DB Schema section; fix before first reader.

No new scan command: discovery is fonzie-local via libfacade_font.

## Flow

```
1. Blueprint: font("led")
2. facaded: SQL ranking on font_types → path, or nothing
3. Stylesheet carries type + optional resolved path per font slot
4. Face honors the type its way:
   - bitmap face: libfacade_font loads path, else local fallback
   - web/TUI face: maps type to native mechanism (CSS stack, terminal)
```

## Blueprint portability

- Blueprints use type names only — never paths
- Type names are a fixed set (9 standard types)
- Different systems resolve different actual fonts for the same type
- Visual appearance varies, but semantic meaning is preserved
- Custom types are possible but won't port — use standard types in shared blueprints

## fonzie UI — Fonts tab

fonzie is the assignment app. Its Fonts tab lets the user browse, preview,
and assign fonts to the 9 types.

### Scanning sources

1. **fontconfig** — system-wide scan (aggregates all configured directories)
2. **User font directories** — `$XDG_CONFIG_HOME/fonzie/font_dirs`, one path
   per line. Scanned for `.ttf`/`.otf` files and added alongside fontconfig
   results. Covers fonts the admin dropped outside standard paths.

### Preview rendering

libfacade_font rasterizes via freetype (no ImageMagick dependency):

```
Font Family Name (Style)
AaBbCcDdEeFfGg 0123456789
```

Cached at `$XDG_CACHE_HOME/fonzie/font_previews/{md5}.png`. Invalidated when
font file mtime changes.

### UI layout (blueprint sketch)

```
Box[ text("Fonts") orientation("vertical")
  Label[ text("Font Types — assign a font to each type") ]

  # Font directory management
  Label[ text("Font Directories") ]
  ComboBox[ name("font_dir_list") Var[ bind("font_dir_list") ] ]
  Box[ orientation("horizontal")
    Entry[ name("font_dir_add") placeholder("/path/to/fonts") ]
    Button[ text("Add") onclick("font_dir_add") ]
    Button[ text("Remove") onclick("font_dir_remove") ]
    Button[ text("Rescan") onclick("font_rescan") ]
  ]
  Separator[]

  # One row per type (9 rows in scrolled viewport)
  ScrolledViewport[
    Box[ orientation("vertical")
      Box[ orientation("horizontal")
        Label[ text("sans") width(60) ]
        Label[ text("Clean, modern") width(200) ]
        ComboBox[ name("font_sans") Var[ bind("font_sans") ] ]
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
| `font_dir_add` | Add path to font_dirs file, rescan |
| `font_dir_remove` | Remove selected dir, rescan |
| `font_rescan` | Re-scan all sources (fontconfig + user dirs) |
| `font_apply` | Save all type→font mappings via CMD_SET_FONT |
| `font_reset` | Reload current mappings from DB (CMD_STATE_FONTS) |

### Variables

One ComboBox options var per type (`font_sans`, `font_mono`, ...) populated
after scan. One preview URI var per type (`preview_sans`, ...) pointing to
cached PNG.

## Implementation order

1. **libfacade_font** — scan (fontconfig + user dirs), fallback, load/cache, preview
2. **NULL-PK fix** — normalize `store_font_set` before first reader
3. **CMD_SET_FONT scope fields** — add face/theme/app to wire payload
4. **Read path** — wire `store_font_get` into stylesheet build (resolution)
5. **fonzie Fonts tab** — blueprint + signal handlers
6. **Preview cache** — mtime-keyed PNG cache in `$XDG_CACHE_HOME`
7. **Testing** — scan, preview, DB round-trip, resolution ranking

## Future

- Per-face / per-theme / per-app override rows (schema ready, UI deferred)
- Font weight/style selection (separate from file pick)
- Real-time preview as user scrolls ComboBox
- Import custom fonts to `~/.local/share/fonts/`