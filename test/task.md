## All bugs fixed

- **countdown toggle 2→1 crash** — `g_reloading` flag + `masque_bind_reload()` helper
- **Title not showing in 2nd window** — `_to(surface_id)` migration
- **countdown2 2-window veneer crash** — veneer now uses `masque_face_wait_for_tree()` instead of hand-rolled startup loop
