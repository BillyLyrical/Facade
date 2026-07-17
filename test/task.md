
test files
uint8_cmd


## What's broken

### countdown2.masque (2-window mode) — veneer crashes

**Symptom:** When countdown starts with `countdown2.masque` (2 Windows under App), veneer receives the tree, builds 2 windows, but then exits with "no tree received".

**Likely cause:** Race between `g_idle_add(rebuild_tree)` and the startup wait loop.

### countdown toggle 2→1 — veneer crashes on respawn

**Symptom:** Toggle from 2-window to 1-window: countdown closes surface, registers `countdown.masque`, masqued spawns new veneer, veneer crashes receiving single-window tree.

**Likely same root cause** as above — veneer startup race with `on_done` / `rebuild_tree`.

### Title not showing in "Countdown Log" (2-window mode)

**Symptom:** In `countdown2.masque`, the "Countdown Log" window has `Title[ text(Var[bind("count") default("100")]) ]` but the count never appears.

**Likely cause:** `push_display()` sends vars only to `active_surface_idx` (first surface). Vars for `count` and `status` never reach the second surface.

**Fix:** Use `masque_bind_send_var_string_to(surface_id, ...)` to send vars to each surface explicitly.


