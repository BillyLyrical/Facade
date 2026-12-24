# Window Capture (image + text)

## Overview

Apps can request a PNG image or a plain UTF-8 text grid of any rendered
surface. The capture flows **directly app↔face** over the data channel —
no facaded relay, same path as signals and vars.

```
App ──CAPTURE_REQUEST──────────▶ face
App ◀──CAPTURE_IMAGE──────────── face
App ──CAPTURE_TEXT_REQUEST─────▶ face
App ◀──CAPTURE_TEXT───────────── face
```

Use cases: thumbnails, previews, accessibility snapshots, LLM look-loops
(text is cheaper than pixels), debugging.

## Wire Protocol

Image (Face set 0x26–0x27) and text (0x2D–0x2E):

| Constant | Value | Direction | Payload |
|----------|-------|-----------|---------|
| `CMD_CAPTURE_REQUEST` | 0x26 | app → face | (none) |
| `CMD_CAPTURE_IMAGE` | 0x27 | face → app | `[u32 png_len][u8 png_data...]` |
| `CMD_CAPTURE_TEXT_REQUEST` | 0x2D | app → face | (none) |
| `CMD_CAPTURE_TEXT` | 0x2E | face → app | `[u32 text_len][u8 utf8...]` |

Session and surface are in the 4-byte header. No extra request fields needed.

Response `len = 0` means: face does not support that capture kind, or
capture failed. No separate error command — zero-length is the error.
A face that registers no handler gets an automatic `len = 0` reply.

### Text payload

- UTF-8 lines, one per screen row, `'\n'` separated
- **Includes chrome** — tab strip, help line, decorations ("what the
  user sees", not a widget-tree dump)
- **No ANSI / no colours.** Colour lives in the PNG path.

### Sequence

1. App registers callback via `facade_bind_on_capture(b, fn, ud)`
   (and/or `facade_bind_on_capture_text`)
2. App calls `facade_bind_capture_surface(b, surface_id)` or
   `facade_bind_capture_text(b, surface_id)`
3. Bind library sends `CMD_CAPTURE_REQUEST` / `CMD_CAPTURE_TEXT_REQUEST`
   directly to the face's app server
4. Face captures its window (PNG and/or UTF-8 grid)
5. Face sends `CMD_CAPTURE_IMAGE` / `CMD_CAPTURE_TEXT` back to the app
6. Bind library invokes the app's callback with the buffer

## App API

```c
typedef void (*facade_capture_fn)(facade_bind_t *b, uint16_t surface_id,
                                  const uint8_t *png, size_t len, void *ud);

/* Register callback (once, before any capture requests) */
int facade_bind_on_capture(facade_bind_t *b, facade_capture_fn fn, void *ud);

/* Fire a capture request on a specific surface */
int facade_bind_capture_surface(facade_bind_t *b, uint16_t surface_id);
```

- `facade_bind_capture_surface` returns 0 on success (request sent), negative on error
- Callback fires once when the image arrives
- `png` is valid for the duration of the callback; caller must copy if needed
- `len = 0` in callback means capture failed or unsupported
- Multiple concurrent captures on different surfaces are safe

### Example

```c
static void on_capture(facade_bind_t *b, uint16_t sid,
                       const uint8_t *png, size_t len, void *ud) {
    if (len == 0) { fprintf(stderr, "capture failed\n"); return; }
    FILE *f = fopen("screenshot.png", "wb");
    fwrite(png, 1, len, f);
    fclose(f);
}

facade_bind_on_capture(b, on_capture, NULL);
facade_bind_capture_surface(b, surface_id);
```

## Face Implementation

Each face implements capture using its native toolkit. The face
receives `CMD_CAPTURE_REQUEST`, captures the surface identified by the
header's `surface_id`, encodes to PNG, and sends `CMD_CAPTURE_IMAGE`.

### veneer (GTK3)

```c
GdkWindow *win = gtk_widget_get_window(surface->window);
GdkPixbuf *pix = gdk_pixbuf_get_from_window(win, 0, 0, -1, -1);
gchar *buf; gsize len;
gdk_pixbuf_save_to_buffer(pix, &buf, &len, "png", NULL, NULL);
// send buf, len as CMD_CAPTURE_IMAGE
g_free(buf); g_object_unref(pix);
```

### Face checklist

1. Handle `CMD_CAPTURE_REQUEST` in the command dispatch (face_cmd.c or equivalent)
2. Look up the surface by `surface_id` from the header
3. Capture using native API
4. Encode to PNG
5. Send `CMD_CAPTURE_IMAGE` with `[u32 len][bytes]` payload
6. On failure or unsupported: send `CMD_CAPTURE_IMAGE` with `len = 0`

## No Facaded Relay

Capture is direct app↔face over the data channel. `facade_bind_capture_surface()`
sends on `s->face_conn` (the per-surface face connection established at handoff).
The response arrives via `bind_recv.c`'s CMD_CAPTURE_IMAGE case, same dispatch
path as vars and signals.

No facaded involvement. No new state machines. Two commands slotted into the
existing direct-channel infrastructure.

## Implementation Order

1. Add `CMD_CAPTURE_REQUEST` (0x26) and `CMD_CAPTURE_IMAGE` (0x27) to `wire.h`
2. Add dispatch case in `face_cmd.c` (face side)
3. Add relay case in `facaded/session/face_handlers.c`
4. Add relay case in `facade/src/bind/bind_recv.c` (app side)
5. Implement `facade_bind_capture_surface()` in bind library
6. Add `facade_face_on_capture()` callback in face library
7. Implement in veneer (simplest — GDK has `gdk_pixbuf_get_from_window`)
8. Update `ipc_flow.md` and `face.md` with new commands

## Design Notes

- **PNG not raw pixels**: avoids pixel format negotiation between faces.
  Each face uses its native PNG encoder. Decoding is trivial on the
  app side (stb_image, GdkPixbuf, etc.).
- **Text is a parallel path, not a PNG mode**: agent loops that only
  need characters pay nothing for pixels. `len = 0` is the "unsupported"
  answer on either path independently.
- **Async not blocking**: IPC round-trip is hundreds of microseconds at
  best. Callback avoids blocking the app's event loop.
- **No caching**: each request captures current state. Caching is the
  app's responsibility.
- **No rect/region**: first version captures the full window. Cropping
  is the app's job. Can add `CMD_CAPTURE_RECT` later if needed.
- **surface_id in header**: session-local window index (pair with
  `session` in the header — not a global id). Facaded knows which face
  currently renders that `(session, surface)`,
  no need for the request to name the face explicitly.

## Per-face

- **veneer (GTK3)**: `gdk_pixbuf_get_from_window` → PNG. Text: `len = 0`.
- **pewter (TUI)**: SLsmg grid → UTF-8 text (chrome on). PNG is that grid
  rasterised (embedded font + stylesheet RGB). See `faces/pewter/plan.md`.
- **trinket (Tk)**: `XGetImage` on the first toplevel → RGB → libpng.
  Text: `len = 0`.
- **flintlock (FLTK)**: `fl_read_image` on the first `Fl_Double_Window` → RGB →
  `fl_write_png` (temp file read-back). Text: `len = 0`.
- **dandy (WebKitGTK)**: `gdk_pixbuf_get_from_window` on the surface's
  GtkWindow → PNG. Text `len = 0`.

Gate: `test/screenshot/test_capture.sh` (acme ↔ veneer PNG),
`test/pewter/test_capture.sh` (pewter text + PNG),
`test/trinket/test_capture.sh` (trinket XGetImage PNG).
