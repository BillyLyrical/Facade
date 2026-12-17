# Face Capabilities — Engine Negotiation

> Status: Proposal
> Date: 2026-07-14
> Needed by: Mnemonics, future widget-specific transformations

## The idea

Faces declare their engine (gtk3, gtk4, qt, wx, raylib) during registration.
The face library loads a capability table for that engine and transforms
widget tree data accordingly. Blueprints stay portable, faces stay simple,
transformations are centralized.

## The problem

Toolkit-specific syntax leaks into blueprints:

```
# GTK uses _ for mnemonics
Button[ text("_Send") ]     # works in GTK, breaks in Qt

# Qt/wx use & for mnemonics
Button[ text("&Send") ]     # works in Qt, breaks in GTK

# Raw text — no mnemonics
Button[ text("Send") ]      # works everywhere, no keyboard shortcut
```

Blueprint authors shouldn't choose toolkit syntax. The framework should
adapt. Same problem exists for other toolkit differences: placeholder
text encoding, popup sizing, keyboard navigation patterns.

## The solution

### Engine registration

Face calls `facade_face_set_engine()` after connect, before hello:

```c
facade_face_conn_t *face = facade_face_connect(uri, session_id);
facade_face_set_engine(face, "gtk3");  // declare engine
facade_face_hello(face, listen_uri);
```

### Capability table

Face library contains a static table of engine capabilities:

```c
typedef struct {
    const char *engine;
    const char *mnemonic_char;   // "_" for gtk, "&" for qt/wx, NULL for none
    int         has_placeholder; // 1 = supports placeholder text
    int         has_mnemonics;   // 1 = supports keyboard accelerators
    int         popup_sizing;    // 1 = can set dropdown height
    // ... more capabilities as needed
} engine_caps_t;

static const engine_caps_t engine_table[] = {
    { "gtk3",   "_", 1, 1, 1 },
    { "gtk4",   "_", 1, 1, 1 },
    { "qt",     "&", 1, 1, 1 },
    { "wx",     "&", 1, 1, 1 },
    { "raylib", NULL, 0, 0, 0 },
    { NULL, NULL, 0, 0, 0 }
};
```

### Text transformations

When the face library processes text properties, it transforms based
on engine capabilities:

**Mnemonics (`{X}` syntax):**
- Input: `"{S}end"` from blueprint
- GTK engine: output `"_Send"` to face
- Qt/wx engine: output `"&Send"` to face
- Raylib engine: output `"Send"` (no mnemonic support)

**Transformation happens in the face library, not the face.**
Face receives pre-processed text, calls toolkit API directly.

## API

```c
/* Engine registration — call after connect, before hello */
FACADE_API int facade_face_set_engine(facade_face_conn_t *f, const char *engine);

/* Capability query — for faces that want to check */
FACADE_API const char *facade_face_engine(const facade_face_conn_t *f);
FACADE_API int facade_face_has_capability(const facade_face_conn_t *f, const char *cap);
```

## Use case: Keyboard mnemonics

### Blueprint syntax

```
Button[ text("{S}end") ]       # mnemonic on S
MenuItem[ text("{O}pen") ]     # mnemonic on O
Label[ text("{N}ame") ]        # mnemonic on N (focuses next Entry)
```

`{X}` = mnemonic character. Any single char A-Z, a-z, 0-9.

### Flow

```
1. Blueprint: text("{S}end")
2. facaded sends widget tree to face library
3. Face library sees engine="gtk3", transforms → "_Send"
4. Face receives on_prop(PROP_TEXT, "_Send")
5. Face calls gtk_button_new_with_label("_Send")
6. GTK shows "Send" with S underlined, Alt+S activates
```

### Affected widgets

| Widget | GTK3/4 | Qt | wxWidgets | Notes |
|--------|--------|-----|-----------|-------|
| Button | `gtk_button_new_with_mnemonic()` | `QPushButton("&Send")` | `wxButton("&Send")` | Alt+key activates |
| MenuItem | `gtk_menu_item_new_with_mnemonic()` | `QAction("&Open")` | `wxMenuItem("&Open")` | Alt+key activates |
| Checkbox | `gtk_check_button_new_with_mnemonic()` | `QCheckBox("&Accept")` | `wxCheckBox("&Accept")` | Alt+key toggles |
| Radio | `gtk_radio_button_new_with_mnemonic()` | `QRadioButton("&Yes")` | `wxRadioButton("&Yes")` | Alt+key selects |
| Label | `gtk_label_new_with_mnemonic()` | `QLabel("&Name")` | `wxStaticText("&Name")` | Focus target for Entry |

### Label → Entry pattern

Label with mnemonic focuses the next Entry:

```
Box[ orientation("horizontal")
  Label[ text("{N}ame") ]
  Entry[ placeholder("John") ]
]
```

GTK: `gtk_label_set_mnemonic_widget(label, entry)` — Alt+N focuses the Entry.
Qt: Set buddy with `QLabel::setBuddy(entry)`.
wx: Use `wxStaticText::SetAccel()` or manual focus.

## Implementation

### Face library changes

```c
// face_internal.h
struct facade_face_client {
    // ... existing fields ...
    char engine[32];           // "gtk3", "qt", etc.
    const engine_caps_t *caps; // pointer into engine_table
};

// face.c
int facade_face_set_engine(facade_face_conn_t *f, const char *engine) {
    if (!f) return FACADE_FACE_ERR_CONN;
    strncpy(f->engine, engine, sizeof(f->engine) - 1);
    f->caps = engine_lookup(engine);
    return 0;
}

// Text transformation (called during tree parsing)
static void transform_text(facade_face_conn_t *f, char *text, size_t len) {
    if (!f->caps || !f->caps->has_mnemonics) return;
    if (!f->caps->mnemonic_char) return;

    // Find {X} pattern, replace with mnemonic_char + X
    char *p = text;
    while ((p = strstr(p, "{")) != NULL) {
        if (p[1] && p[2] == '}') {
            char mnemonic = p[1];
            *p = f->caps->mnemonic_char[0];
            p[1] = mnemonic;
            memmove(p + 2, p + 3, strlen(p + 3) + 1);
        }
        p++;
    }
}
```

### Face changes

**veneer (GTK3):**
```c
// In on_prop callback, text is already transformed
static void on_prop(...) {
    if (pkey == PROP_TEXT && type == TAG_STRING) {
        // Text already has _X format from face library
        if (GTK_IS_BUTTON(w->gtk))
            gtk_button_set_label(GTK_BUTTON(w->gtk), str);
    }
}
```

No changes needed in face — the face library transforms text before
the face sees it. Face calls normal widget creation APIs.

### Files touched

| File | Change |
|------|--------|
| `facade/src/face/face.h` | Add `facade_face_set_engine()`, `facade_face_engine()`, `facade_face_has_capability()` |
| `facade/src/face/face.c` | Implement engine registration, capability table, text transformation |
| `facade/src/face/face_internal.h` | Add `engine[]` and `caps` fields to struct |
| `facade/src/face/face_tree.c` | Call `transform_text()` during tree parsing |
| `faces/veneer/main.c` | Add `facade_face_set_engine(face, "gtk3")` after connect |
| `faces/rapture/main.c` | Add `facade_face_set_engine(face, "raylib")` after connect |

## Future capabilities

The engine table can be extended for other toolkit differences:

| Capability | Description |
|------------|-------------|
| `mnemonic_char` | Character prefix for keyboard accelerators |
| `has_placeholder` | Supports placeholder text on Entry/ComboBox |
| `has_mnemonics` | Supports keyboard accelerators |
| `popup_sizing` | Can set dropdown/popup height |
| `has_tooltips` | Supports hover tooltips |
| `has_accelerators` | Supports global keyboard shortcuts |
| `text_encoding` | UTF-8, ASCII, etc. |

## Migration

1. Add engine registration API to face library
2. Add `facade_face_set_engine()` call to veneer, rapture, waxeye
3. Add text transformation in face_tree.c
4. Update blueprint syntax to use `{X}` for mnemonics
5. No face changes needed — transformations are transparent

## Alternative: Face-side processing

If the face library approach is too complex, faces can parse `{X}`
themselves. Each face implements its own mnemonic extraction:

```c
// Face helper (duplicated in each face)
char extract_mnemonic(const char *text, char *out) {
    const char *p = strchr(text, '{');
    if (p && p[1] && p[2] == '}') {
        *out = p[1];
        return 1;
    }
    *out = 0;
    return 0;
}
```

This duplicates logic across faces but requires no API changes.
The capability approach is cleaner for the long term.
