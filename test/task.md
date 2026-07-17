## All bugs fixed

- **countdown toggle 2→1 crash** — `g_reloading` flag + `masque_bind_reload()` helper, `WNOHANG` waitpid, veneer SIGTERM exits via g_running check
- **Title not showing in 2nd window** — `_to(surface_id)` migration
- **countdown2 2-window veneer crash** — `masque_face_wait_for_tree()` in veneer, waitpid with WNOHANG so masqued doesn't hang, veneer actually exits on SIGTERM
