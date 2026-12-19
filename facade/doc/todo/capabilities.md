# Face Capabilities — Registration, Year + Bitmap

> Status: Post-demo work. Mechanism sketched; policy undecided.
> Date: 2026-07-19 (consolidated from capabilities.md + capability_checking.md)
> Related: `../doc/wire.md` (FACE_HELLO carries dialects — pattern to follow),
> `facade/src/face/face.c` (`facade_face_set_capabilities()` exists, never sent),
> `facade/src/broker/store/face.c` (DB columns exist, unused)

## The idea

When a face registers with the broker, it sends a capability map. The broker
stores it in the DB. From then on, the broker knows what that face can do —
which widget opcodes, which property opcodes, and what era of the catalog it
was built for. Once we track that info, we figure out how to use it.

This is NOT per-HELLO negotiation. It happens once at registration (or when
the face binary changes). The DB is the source of truth; sessions consult it.

## What a face declares

Two dimensions:

### 1. YEAR — the catalog era

A coarse integer: the version year the face was built against. Widgets and
properties carry an "introduced in" year from the spec pipeline, so
compatibility becomes one comparison: `widget.year <= face.year`.

YEAR is the cheap coarse filter — "does this face's era predate this widget
at all?" It answers the question without consulting a bitmap.

### 2. Bitmap — precise opcode support

A per-face bitmap of which catalog widget ids and property opcodes it
supports. O(1) check, same generation machinery as `allowed_props.h`.

The bitmap is the precise answer: "exactly which ids does this face handle?"

They compose: YEAR filters by era, bitmap confirms by id. A face built for
2025 might still lack a 2024 widget if the toolkit doesn't support it — the
bitmap catches that; YEAR alone wouldn't.

## Registration flow

```
Face binary starts
  → connects to facaded (UDS)
  → sends registration: year + widget bitmap + prop bitmap
  → broker stores in faces table (capabilities_widget, capabilities_props BLOBs)
  → face proceeds with normal FACE_HELLO / INIT lifecycle
```

The registration is a one-time act per face binary. If the face is rebuilt
against a newer catalog year, it re-registers with updated caps. The broker
overwrites the stored map.

## What exists today (verified inventory)

| Piece | State |
|-------|-------|
| `facade_face_set_capabilities()` | Exists in libfacade-face; stores widget/prop lists locally; **never sent on wire** |
| FACE_HELLO payload | Carries style dialects only — no caps field |
| DB `capabilities_widget` / `capabilities_props` | BLOB columns exist in faces table; nothing writes or reads them |
| Broker capability consumption | None — broker ignores what a face can/can't do |
| Style dialect negotiation | Working (the pattern to follow for wire format) |
| Spec pipeline "introduced in" year | Not yet propagated to widget/prop metadata |

## What needs building

1. **Wire format** — extend the registration handshake (or add a CMD_CAPS
   sibling) to carry: year (u16), widget bitmap, prop bitmap. Follow the
   dialect pattern: variable-length payload after fixed fields.

2. **Face side** — `facade_face_set_capabilities()` already stores locally;
   add a send step at registration time. The face binary knows its own year
   (compile-time constant from VERSION or spec pipeline).

3. **Broker side** — on receipt, write to `capabilities_widget` /
   `capabilities_props` BLOBs in the faces table. Read path: any session
   setup can query "what does this face support?" before emitting a tree.

4. **Spec pipeline** — propagate "introduced in" year into widget/prop
   metadata so YEAR comparison is possible without manual annotation.

## What we do NOT decide yet (policy, post-tracking)

Once the broker *knows* what faces support, the next questions are:

- **Fallback strategy**: reject the blueprint? Degrade with a substitute
  widget? Skip unsupported subtrees? Per-widget policy (critical vs decorative)?
- **Where the check lives**: broker at emit time (has tree + face caps), or
  face lib at receive time as a backstop?
- **Private opcodes (>1,000,000)**: direction settled — faces receiving an
  unsupported private opcode complain loudly. Public catalog opcodes are the
  broker's responsibility to filter.

These are policy decisions for later. The mechanism (track caps) comes first;
the consumption (filter/degrade/skip) follows when there's a named consumer.

## Engine negotiation (downstream consumer)

Once YEAR + bitmap are tracked, engine-specific transformations become
possible: the broker knows a face is gtk3-era-2025 with mnemonics support,
so it can transform `{X}` → `_X` before emitting text properties. This is a
*consumer* of the capability map, not the registration itself.

## Optional complex capabilities (beyond year + bitmap)

The registration payload also carries optional structured declarations —
things more complex than a flat opcode list that the broker needs to know
to emit correct trees. These are opt-in: a face that doesn't send them gets
default behavior (no transformation, no special handling).

### Button hot keys / mnemonics

The `{X}` blueprint syntax declares a mnemonic character on a button label.
How that renders depends on the toolkit:

| Engine | Mnemonic char | Mechanism |
|--------|--------------|-----------|
| gtk3/gtk4 | `_` | `gtk_button_new_with_mnemonic()` |
| qt/wx | `&` | `QPushButton("&Send")` |
| FLTK | none | Strip mnemonics entirely |

The face declares its mnemonic support at registration:

```c
/* Optional: declare mnemonic capability */
typedef struct {
    char     mnemonic_char;   /* '_' for gtk, '&' for qt/wx, 0 = none */
    uint8_t  label_buddy;     /* 1 = Label→Entry focus pattern works */
} facade_mnemonic_caps_t;

int facade_face_set_mnemonics(facade_face_conn_t *f,
                              const facade_mnemonic_caps_t *caps);
```

Broker stores this alongside the bitmap. At tree-emit time, if the face
declares mnemonics, broker transforms `{X}` → `<char>X` in text properties
before sending NEW_SURFACE. If the face declares none, broker strips `{X}`
to plain text. The face never sees blueprint syntax — it receives toolkit-native
strings and calls its API directly.

### Other optional declarations (future examples)

| Capability | What face declares | Why broker needs it |
|------------|-------------------|---------------------|
| Mnemonics/hot keys | char + buddy support | Text transformation at emit time |
| Placeholder text | yes/no | Strip or keep placeholder props |
| Popup sizing | max dropdown height | Clamp/compute size hints |
| Tooltips | yes/no | Skip tooltip props if unsupported |
| Accelerators | global shortcut support | Emit or suppress accel bindings |

Each is optional. The registration payload is extensible: fixed core (year +
bitmaps) followed by optional TLV sections. A face sends only what it supports;
the broker applies defaults for anything absent.

This is future work. The foundation (registration + storage of year + bitmap)
must exist first. Optional declarations layer on top once the wire format and
DB schema are proven.

## Relationship to style dialects

Style dialects already negotiate at FACE_HELLO time (up to 4 dialect bytes,
broker filters stylesheets by them). Capabilities follow the same pattern but
at a different lifecycle point:

| | Style dialects | Capabilities |
|--|--|--|
| When | Per-HELLO (every connection) | Registration (once per binary) |
| What | "I can render CSS/QSS/facade-kv" | "I support these opcodes, built for this year" |
| Stored | Not persisted (transient) | DB BLOBs (persistent) |
| Consumer | Stylesheet resolution | Future: tree filtering / fallback |

Capabilities are more stable than dialects — a face binary doesn't change its
widget support between connections. Hence registration-time, not per-HELLO.

## Reflection / capability request (pondered)

Registration is push: the face tells the broker once at startup. But there's
a complementary pull pattern worth pondering — a **capability request** command
that asks a *running* face "what can you actually do right now?"

```
CMD_CAPS_REQUEST  →  face answers with its current capability map
CMD_CAPS_RESPONSE ←  year + bitmap + optional TLV sections
```

Use cases that registration alone doesn't cover:

- **Dynamic faces** — a face that loads plugins or extensions at runtime and
  its opcode set changes after registration. A request re-reads the truth.
- **Diagnostics / admin** — groucho or fonzie asks "what does veneer support?"
  without consulting the DB (which might be stale if the face was rebuilt but
  not re-registered).
- **Version drift detection** — broker compares stored caps vs live answer;
  mismatch logs a warning ("face binary changed since registration").
- **Hot-reload awareness** — after a face swaps its widget table, it could
  proactively send CMD_CAPS_RESPONSE to refresh the broker's view.

This is speculative — no named consumer today. But the wire shape is trivial
(one request cmd, one response cmd in the private or admin zone), and the
payload is identical to what registration already carries. Pondering it now
costs nothing; implementing it waits for a real need.

Possible home: admin zone (groucho/fonzie query) or face lifecycle zone
(broker re-reads after hot-reload). Committee decides if/when it ships.