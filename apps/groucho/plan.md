# groucho — Masque Admin App

## What is this?

groucho is a masque app that manages the system. It connects as admin,
registers its own blueprint, and uses the rendered UI to let users manage
blueprints, facades, logics, and preferences. Whatever facade the user
prefers renders groucho's UI — it's just another masque app.

## Architecture

```
groucho ──BIND──▶ masqued ──admin/──▶ store (DB)
                    │
                    ├── CMD_* (writes): groucho sends, admin/ enforces
                    ├── STATE_* (reads): groucho queries, gets lists
                    └── signal/var: facade ↔ groucho (via handoff)
```

groucho doesn't own any UI. It defines a blueprint. The facade renders it.
groucho handles signals from the facade and translates them to admin commands.

## UI blueprint

```
App[ Window[ title("Groucho") width(500) height(350) Box[ orientation("vertical")
  Box[ orientation("horizontal")
    Label[ text("Blueprints:") ]
    ComboBox[ name("bp_select") options("") ]
    Button[ text("Refresh") onclick("bp_refresh") ]
  ]
  Box[ orientation("horizontal")
    Entry[ name("bp_logic") placeholder("logic") ]
    Entry[ name("bp_name") placeholder("name") ]
    Entry[ name("bp_path") placeholder("path") ]
    Button[ text("Add") onclick("bp_add") ]
    Button[ text("Remove") onclick("bp_remove") ]
  ]
  Separator[]
  Box[ orientation("horizontal")
    Label[ text("Facades:") ]
    ComboBox[ name("fac_select") options("") ]
    Button[ text("Refresh") onclick("fac_refresh") ]
  ]
  Box[ orientation("horizontal")
    Entry[ name("fac_id") placeholder("id") ]
    Entry[ name("fac_path") placeholder("path") ]
    Entry[ name("fac_name") placeholder("name") ]
    Button[ text("Add") onclick("fac_add") ]
    Button[ text("Remove") onclick("fac_remove") ]
    Button[ text("Default") onclick("fac_default") ]
  ]
  Separator[]
  StatusBar[ name("status") text("Ready") ]
] ] ]
```

## Signal flow

1. groucho starts, connects as admin (`is_admin=1`)
2. Registers blueprint, waits for tree (via veneer or preferred facade)
3. surface_id obtained → sends STATE_BLUEPRINTS and STATE_FACADES queries
4. on_state callback fires → extracts names → sends var updates to populate ComboBox options
5. User selects item + clicks action button
6. Signal fires → groucho handler sends CMD_* command
7. on_ack callback fires → updates status bar → re-queries state to refresh UI

## Files

```
apps/groucho/
├── plan.md
├── main.c          # Entry: connect, register, poll, handle signals
├── Makefile
└── groucho-admin-v0.1.blueprint  # UI layout (loaded at runtime)
```

Single .c file is fine for v0.1. groucho is a thin signal↔command bridge.
Blueprint lives in a separate file so it can be edited without recompiling.

## main.c structure

```c
// GROUCHO_BP: inline blueprint text
// handle_state_blueprints(): parse STATE_BLUEPRINTS → build options → send var
// handle_state_facades(): parse STATE_FACADES → build options → send var
// on_state(): dispatch by msg_type to handler
// on_ack(): update status bar
// on_signal("bp_add/bp_remove/fac_add/fac_remove/fac_default"): log + status
// on_signal("bp_refresh/fac_refresh"): re-query state
// main: connect as admin, register blueprint, poll loop
```

## Build

```makefile
LDFLAGS += -L../../masque/lib -lmasque-bind -L../../masque/src/com -lipc \
           -L$(NNG_DIR)/build -lnng -lpthread
```

Same as any masque app. Links libmasque-bind.so from masque/lib/.

## Entry in config

```ini
[prefs]
admin = groucho
```

masqued only allows admin commands from apps listed here.

## Status

v0.1 complete:
- ✅ Blueprint with ComboBox, Entry, Button widgets
- ✅ on_state parses STATE_BLUEPRINTS and STATE_FACADES responses
- ✅ on_ack updates status bar
- ✅ Signal handlers for all buttons
- ✅ Poll loop with dual-socket (BIND + FACE) awareness
- ✅ Links against libmasque-bind.so, clean build
