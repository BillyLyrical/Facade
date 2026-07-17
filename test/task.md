
## What's broken

### countdown2.masque (2-window mode) — veneer crashes

**Symptom:** When countdown starts with `countdown2.masque` (2 Windows under App), veneer receives the tree, builds 2 windows, but then exits with "no tree received".

**Likely cause:** Race between `g_idle_add(rebuild_tree)` and the startup wait loop.

### countdown toggle 2→1 — veneer crashes on respawn

**FIXED:** Added `g_reloading` flag to countdown — `on_face_crashed` and `on_last_surface` now ignore disconnects during blueprint reload.

### Title not showing in "Countdown Log" (2-window mode)

**FIXED:** `push_display()` already uses `masque_bind_send_var_string_to()` for all surfaces (from the footgun fix).


