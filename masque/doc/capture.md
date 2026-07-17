# Window Image Capture

## Overview

Apps can request a PNG image of any rendered surface. The capture flows
through masqued: app asks, masqued relays, facade captures natively,
image returns through masqued to the app.

```
App ──CAPTURE_REQUEST──▶ masqued ──CAPTURE_REQUEST──▶ facade
App ◀──CAPTURE_IMAGE──── masqued ◀──CAPTURE_IMAGE──── facade
```

Use cases: thumbnails, previews, accessibility snapshots, debugging.

## Wire Protocol

Two new commands in the Face set (0x20–0x25):

| Constant | Value | Direction | Payload |
|----------|-------|-----------|---------|
| `CMD_CAPTURE_REQUEST` | 0x26 | masqued → facade | (none) |
| `CMD_CAPTURE_IMAGE` | 0x27 | facade → masqued | `[u32 png_len][u8 png_data...]` |

Session and surface are in the 4-byte header. No extra request fields needed.

Response `png_len = 0` means: facade does not support capture, or capture
failed. No separate error command — zero-length is the error.

### Sequence

1. App calls `masque_bind_capture_surface(surface_id, cb, ud)`
2. Bind library sends `CMD_CAPTURE_REQUEST` to masqued via BIND socket
3. masqued looks up the facade for that surface, forwards `CMD_CAPTURE_REQUEST` on the FACE socket
4. Facade captures its window into PNG
5. Facade sends `CMD_CAPTURE_IMAGE` with PNG payload back to masqued
6. masqued relays the image to the app's BIND connection
7. Bind library invokes the app's callback with the PNG buffer

## App API

```c
typedef void (*masque_capture_fn)(const uint8_t *png, size_t len, void *ud);

int masque_bind_capture_surface(uint16_t surface_id,
                                masque_capture_fn cb,
                                void *ud);
```

- Returns 0 on success (request sent), -1 on error (no surface, not connected)
- Callback fires once when the image arrives
- `png` is valid for the duration of the callback; caller must copy if needed
- `len = 0` in callback means capture failed or unsupported
- Multiple concurrent captures on different surfaces are safe
- Multiple captures on the same surface: undefined (don't do it)

### Example

```c
static void on_capture(const uint8_t *png, size_t len, void *ud) {
    if (len == 0) { fprintf(stderr, "capture failed\n"); return; }
    FILE *f = fopen("screenshot.png", "wb");
    fwrite(png, 1, len, f);
    fclose(f);
}

masque_bind_capture_surface(surface_id, on_capture, NULL);
```

## Facade Implementation

Each facade implements capture using its native toolkit. The facade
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

### rapture (Raylib)

```c
Image img = LoadScreenData();          // reads framebuffer
unsigned char *png = ExportImageToMemory(img, IMAGE_FORMAT_PNG, &len);
// send png, len as CMD_CAPTURE_IMAGE
RL_FREE(png); UnloadImage(img);
```

### waxeye (wxWidgets)

```c
wxScreenDC dc;
wxSize sz = dc.GetSize();
wxBitmap bmp(sz.x, sz.y);
wxMemoryDC mem;
mem.SelectObject(basque);
mem.Blit(0, 0, sz.x, sz.y, &dc, 0, 0);
wxImage img = bmp.ConvertToImage();
wxMemoryOutputStream stream;
img.SaveFile(stream, wxBITMAP_TYPE_PNG);
// send stream buffer as CMD_CAPTURE_IMAGE
```

### Facade checklist

1. Handle `CMD_CAPTURE_REQUEST` in the command dispatch (face_cmd.c or equivalent)
2. Look up the surface by `surface_id` from the header
3. Capture using native API
4. Encode to PNG
5. Send `CMD_CAPTURE_IMAGE` with `[u32 len][bytes]` payload
6. On failure or unsupported: send `CMD_CAPTURE_IMAGE` with `len = 0`

## masqued Relay

masqued routes `CMD_CAPTURE_REQUEST` identically to `CMD_VAR_SET` — it
looks up the face entry for the surface and forwards on the FACE socket.
The `CMD_CAPTURE_IMAGE` return is routed back to the requesting app's
BIND connection, same as `CMD_FACE_VAR` and `CMD_FACE_SIGNAL`.

No new state machines. No new lifecycle. Two commands slotted into
existing relay infrastructure.

## Implementation Order

1. Add `CMD_CAPTURE_REQUEST` (0x26) and `CMD_CAPTURE_IMAGE` (0x27) to `wire.h`
2. Add dispatch case in `face_cmd.c` (facade side)
3. Add relay case in `masqued/session/face_handlers.c`
4. Add relay case in `masque/src/bind/bind_recv.c` (app side)
5. Implement `masque_bind_capture_surface()` in bind library
6. Add `masque_face_on_capture()` callback in face library
7. Implement in veneer (simplest — GDK has `gdk_pixbuf_get_from_window`)
8. Implement in rapture
9. Implement in waxeye
10. Update `ipc_flow.md` and `face.md` with new commands

## Design Notes

- **PNG not raw pixels**: avoids pixel format negotiation between facades.
  Each facade uses its native PNG encoder. Decoding is trivial on the
  app side (stb_image, GdkPixbuf, etc.).
- **Async not blocking**: IPC round-trip is hundreds of microseconds at
  best. Callback avoids blocking the app's event loop.
- **No caching**: each request captures current state. Caching is the
  app's responsibility.
- **No rect/region**: first version captures the full window. Cropping
  is the app's job. Can add `CMD_CAPTURE_RECT` later if needed.
- **surface_id in header**: masqued knows which facade owns the surface,
  no need for the request to name the facade explicitly.
