# Face Widget Capability Checking — YEAR + Bitmap

> Status: Problem outline (policy undecided)
> Date: 2026-07-19
> Related: `capabilities.md` (engine negotiation / text transformation),
> `../Vision.md` (open frontiers)

## The problem

A face renders with a toolkit of a particular vintage and feature set. A
blueprint may use widgets or properties that toolkit cannot render — either
because the widget is newer than the toolkit's era, or because the property
was added to the Facade catalog after the face was built.

Today nothing checks this:

- `facade_face_set_capabilities()` exists in libfacade-face and stores
  widget/prop lists in the face struct — but they are **never sent on the
  wire**. No FACE_HELLO field, no CMD carries them.
- The DB has `capabilities_widget` / `capabilities_props` BLOB columns in the
  faces table — nothing writes or reads them.
- Style dialects ARE negotiated (FACE_HELLO carries up to 4 dialect bytes and
  the broker filters stylesheets by them). Capabilities are the missing
  sibling of that mechanism.

So a face that lacks WIDGET_MARKDOWN or PROP_ALT_TEXT simply has to ignore
them per-property, silently, with no signal to anyone about what was dropped
or why.

## The proposed shape (mechanism sketch only)

Two dimensions of capability:

1. **YEAR** — the toolkit/face's era as a coarse integer (e.g. the year the
   face's widget support was frozen). Widgets and properties can carry an
   "introduced in" year from the spec pipeline, so compatibility becomes one
   comparison: `widget.year <= face.year`.

2. **Widget bitmap** — the existing allowed-props bitmap idea applied to
   widgets themselves: a per-face bitmap of which catalog widget ids (and
   property opcodes) it supports. O(1) check, same generation machinery as
   `allowed_props.h`.

YEAR is the cheap coarse filter; the bitmap is the precise one. They compose:
YEAR answers "does this face's era predate this widget at all", the bitmap
answers "exactly which ids".

## What is NOT decided (the actual todo)

Direction settled in `../vision.md` (2026-07-19): **faces should never receive
unsupported widget opcodes from the public catalog — the broker handles
fallbacks.** Private opcodes (>1,000,000) are the exception: a face receiving
one it can't handle complains loudly.

Still open — the mechanism and remaining policy:

- **How** the broker filters/falls back: reject the blueprint, degrade with a
  substitute widget, or skip unsupported subtrees (or per-widget policy —
  critical vs decorative).
- Where the check lives: broker at emit time (has the tree + face caps), or
  face lib at receive time as a backstop.
- How caps reach the broker: extend FACE_HELLO (like dialects) vs a new CMD.
- Whether YEAR belongs in the spec files (propagated by the pipeline like
  opcodes) or in a separate face-maintenance file.

## Current state inventory (verified 2026-07-19)

| Piece | State |
|-------|-------|
| `facade_face_set_capabilities()` | exists, stores locally, never sent |
| FACE_HELLO payload | carries style dialects only |
| DB `capabilities_widget/props` columns | exist, unused |
| Broker capability consumption | none |
| Style dialect negotiation | working (the pattern to follow) |

## Next step when picked up

The direction is set (broker-side filtering, loud complaints for private
opcodes) — pick the mechanism: how caps reach the broker and which fallback
strategy (reject/degrade/skip) applies. The YEAR + bitmap machinery over the
existing spec pipeline is the easy half.