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

Engine table sketch (for when policy is decided):

| Engine | Mnemonic char | Placeholder | Notes |
|--------|--------------|-------------|-------|
| gtk3/gtk4 | `_` | yes | `gtk_button_new_with_mnemonic()` |
| qt/wx | `&` | yes | `QPushButton("&Send")` |
| FLTK | none | no | Strip mnemonics entirely |

Blueprint syntax: `{X}` = mnemonic character. Face library transforms based
on the registered engine + year. Faces receive pre-processed text and call
toolkit APIs directly — no per-face transformation logic needed.

This is future work. The foundation (registration + storage) must exist first.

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