# Font Types

> Status: Proposal — under discussion
> Date: 2026-07-12

## Principle

Blueprints reference Font Types via `font("type_name")` — abstract, portable.
masqued resolves Types to installed font paths. Users configure which installed
font serves each Type, optionally per facade. Blueprints stay portable — no
hardcoded paths, no system-specific font names.

## Font Types

Nine standard types. Blueprints should only use these — custom types won't
port to other systems.

| Type | Purpose | Example fonts |
|------|---------|---------------|
| `led` | Digital displays, 7/14 segment | Px ToshibaLCD 8x8 |
| `pixel` | Bitmap, retro UIs | Px ATI 8x8, Px TandyOld |
| `mono` | Monospace, code, terminals | Liberation Mono, DejaVu Sans Mono |
| `sans` | Clean, modern | Liberation Sans, Noto Sans |
| `serif` | Formal, documents | Liberation Serif, Noto Serif |
| `display` | Headlines, titles, prominent text | Liberation Sans Bold, Noto Sans Display |
| `small` | Footnotes, captions, tiny writing | Liberation Sans (small size) |
| `cursive` | Script, handwriting | Comic Neue, Dancing Script |
| `system` | Platform default | OS default font |

Types are a fixed contract. The DB doesn't enforce the list, but blueprints
that reference non-standard Types won't resolve on systems without that mapping.

## DB Schema

```sql
CREATE TABLE font_types (
    facade TEXT,       -- NULL = global default, or "rapture", "veneer", etc.
    theme TEXT,        -- NULL = no theme override, or theme name
    app TEXT,          -- NULL = no app override, or app identity
    type TEXT,         -- "led", "mono", "sans", etc. (Font Type)
    font_path TEXT,    -- absolute path to installed .ttf/.otf file
    font_name TEXT,    -- human-readable name (for display in groucho)
    PRIMARY KEY (facade, theme, app, type)
)
```

Three override levels. Most specific wins:

| Level | Scope | Example |
|-------|-------|---------|
| `app` | Single app only | groucho uses a different mono font |
| `theme` | All apps using this theme | "dark" theme uses Noto Sans Mono |
| `facade` | All apps using this facade | rapture's default mono font |
| global | Everything (all NULLs) | User's system-wide default |

## Resolution

```
masque_font_resolve(type, facade, theme, app):
  1. DB lookup (facade, theme, app, type) → path found? → return path
  2. DB lookup (facade, theme, NULL, type) → path found? → return path
  3. DB lookup (facade, NULL, NULL, type)  → path found? → return path
  4. DB lookup (NULL, NULL, NULL, type)    → path found? → return path
  5. System fallback                       → return default path for type
  6. Return NULL                           → no font available
```

Most specific level wins. App → theme → facade → global → system default.

### System fallbacks

When no DB entry exists, masqued falls back to a reasonable default per Font Type:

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

## libmasque_font

Shared library serving font Type resolution to facades.

### API

```c
/* Resolve a Font Type + context to a font path */
const char *masque_font_resolve(const char *type, const char *facade,
                                const char *theme, const char *app);

/* Scan installed fonts (for selection UI) */
typedef struct {
    char path[512];
    char name[256];
    char family[128];
} masque_font_info_t;

int masque_font_scan(masque_font_info_t *out, int max);

/* Return list of standard Font Type names */
const char **masque_font_types(int *count);
```

### Dependencies

Links against fontconfig (`-lfontconfig`) for system font scanning.
No other dependencies — lightweight library.

## Font Selection UI

### Standalone tool or groucho tab

A selection interface (standalone CLI or new groucho tab) that:

1. Scans system fonts via fontconfig
2. Groups fonts by heuristic (name contains "mono" → mono, "LCD"/"LED" → led,
   "Bold" → display candidate, etc.)
3. Shows available fonts per type
4. User picks one per type, optionally per facade
5. Stores selection in DB

### Heuristic grouping

Font names contain clues:

| Pattern in font name | Likely Type |
|---------------------|-------------|
| `Mono`, `Console`, `Code` | mono |
| `LCD`, `LED`, `Segment` | led |
| `Pixel`, `Bitmap`, `8x8` | pixel |
| `Bold`, `Display`, `Headline` | display |
| `Script`, `Cursive`, `Hand` | cursive |
| `Small`, `Compact`, `Thin` | small |
| Everything else | sans or serif |

Heuristic is advisory — user overrides via selection UI.

## Flow

```
1. Blueprint: font("led")
2. masqued: masque_font_resolve("led", "rapture", NULL, "groucho")
   → DB: ("rapture", NULL, "groucho", "led") → /usr/share/fonts/pc/Px_Toshi.../Px_ToshibaLCD.ttf
3. masqued sends font path to facade via stylesheet
4. Facade loads the font — never sees Types, just paths
```

## Blueprint portability

- Blueprints use type names only — never paths
- Type names are a fixed set (9 standard types)
- Different systems may resolve different actual fonts for the same type
- Visual appearance varies, but semantic meaning is preserved
- Custom types are possible but won't port — use standard types in shared blueprints
