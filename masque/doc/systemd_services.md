# Managing Masque Apps with systemd

## Overview

Masque apps (groucho, fonzie, countdown) run as systemd user services.
This gives clean start/stop/restart, automatic respawn on crash, and
boot-time startup.

## Service Files

Located at `~/.config/systemd/user/`:

| Service | Binary | Purpose |
|---------|--------|---------|
| masqued.service | ~/bin/masqued | UI broker daemon |
| groucho.service | ~/bin/groucho | Admin UI |
| fonzie.service | ~/bin/fonzie | Font manager |
| countdown.service | ~/bin/countdown | Timer app |

All services:
- Start after `graphical-session.target` and `masqued.service`
- Restart on failure (2s delay)
- Pass `DISPLAY`, `WAYLAND_DISPLAY`, `XDG_RUNTIME_DIR` to child

## Commands

```bash
# Start/stop/restart an app
systemctl --user start groucho
systemctl --user stop groucho
systemctl --user restart groucho

# Check status
systemctl --user status groucho

# View logs (live)
journalctl --user -u groucho -f

# View logs (recent)
journalctl --user -u groucho --no-pager -n 50

# Enable on boot
systemctl --user enable groucho

# Disable on boot
systemctl --user disable groucho

# Reload after editing .service files
systemctl --user daemon-reload
```

## Dependency Chain

```
graphical-session.target
  └── masqued.service
        ├── groucho.service
        ├── fonzie.service
        └── countdown.service
```

Stopping masqued stops all app services first.
Starting any app requires masqued to be running.

## Rebuilding Apps

When you rebuild a binary, you must stop the service first (binary is
text-file-while running):

```bash
systemctl --user stop groucho
make -C ~/dev/Masque/apps/groucho
cp ~/dev/Masque/apps/groucho/groucho ~/bin/groucho
systemctl --user start groucho
```

## Hot Reload vs Restart

- **Blueprint changes** (edit `.masque` file): Just restart the app service.
  The new blueprint is loaded from disk on startup.
- **Facade code changes** (edit veneer/rapture C code): Rebuild the facade,
  then restart the app service. Masqued spawns a fresh facade process.
- **masqued code changes**: `systemctl --user restart masqued` (stops apps too).

## Logs

Logs go to `~/.masque/log/` (app-specific) and systemd journal:

```bash
# App-specific log
cat ~/.masque/log/groucho.log

# systemd journal (includes all service output)
journalctl --user -u groucho --no-pager
```
