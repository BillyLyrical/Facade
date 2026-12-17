# apps/ — How to write a Facade app

## Audience: LLM / dev

Normative guide for implementing apps under `apps/`. Humans: see
[`README.md`](README.md) for the app index; start with `hello/`.

## What is a facade app?

A C program that connects to facaded via the BIND socket, registers a
blueprint, and communicates with a face through signals and vars. Facaded
owns the DB, the config, and the spawning. Your app just handles logic.

## Lifecycle

```
1. facade_bind_connect(uri)              # Connect to facaded
2. facade_bind_hello(name, is_admin)     # Identify yourself
3. facade_bind_register(bp_text)          # Register blueprint
4. [wait for tree]                       # surface_id becomes available
5. [send vars/signals]                   # Update the UI
6. [receive signals]                     # User clicked something
7. facade_bind_disconnect()              # Clean up
```

## Minimal app

```c
#include "bind.h"
#include <stdio.h>
#include <unistd.h>

static facade_bind_t *b;

void on_signal(facade_bind_t *b, const char *name,
               uint8_t type, const void *val,
               uint16_t val_len, void *ud) {
    printf("Signal: %s\n", name);
    if (strcmp(name, "quit") == 0)
        facade_bind_send_shutdown(b);
}

int main(int argc, char **argv) {
    const char *uri = argv[1];
    b = facade_bind_connect(uri);
    facade_bind_hello(b, "my-app", 0);
    facade_bind_on_signal(b, "quit", on_signal, NULL);
    facade_bind_register(b, "App[Button[text(\"Hi\") onclick(\"quit\")]]");

    while (1) {
        int rc = facade_bind_poll(b, 100);
        if (rc < 0) break;
    }
    facade_bind_disconnect(b);
    return 0;
}
```

## Blueprints

A blueprint is a widget tree in bracket syntax. The parser turns it into
bytecode, the emitter serializes it, the face renders it.

```
App[ Window[ title("My App") width(400) height(300)
  Box[ orientation("vertical")
    Label[ text("Hello!") ]
    Button[ text("Click me") onclick("clicked") ]
  ]
]]
```

Key rules:
- App is the root (passthrough, not rendered)
- Window is the first visual widget (required)
- Box is the layout container (orientation: horizontal/vertical)
- `onclick("signal_name")` sends a signal to your app when clicked
- `name("widget_name")` gives a widget a name for var updates

## Signals and vars

**Signals** flow from face → app. User clicks a button, face sends
the signal name to your app via the bind library's callback.

**Vars** flow from app → face. You update a label's text, a button's
label, a combobox's options by sending a var.

```c
/* Update a label */
facade_bind_send_var_string_to(b, surface_id, "my_label", "New text");

/* Update a combobox options list */
facade_bind_send_var_string_to(b, surface_id, "my_combo", "option1,option2,option3");
```

## Event loop

Two options:

```c
/* poll-based (recommended) */
while (running) {
    int rc = facade_bind_poll(b, 100);
    if (rc < 0) break;
}

/* drain-based (for integration with other event loops) */
int fd = facade_bind_fd(b);
while (running) {
    poll(&(struct pollfd){fd, POLLIN, 0}, 1, 100);
    facade_bind_drain(b);
}
```

## Admin apps

Apps listed in `[prefs] admin` in the config can send CMD_* messages
to modify the database.

```c
facade_bind_hello(b, "groucho", 1);  /* is_admin = 1 */

/* Query state */
facade_bind_cmd_query_blueprints(b);
facade_bind_cmd_query_faces(b);

/* Modify state */
facade_bind_cmd_add_face(b, "veneer", "/path/to/veneer", "Veneer");
facade_bind_cmd_remove_blueprint(b, "logic", "name");
facade_bind_cmd_set_default_face(b, "veneer");
```

Register `on_ack` and `on_state` callbacks to receive responses.

## Building

Apps use the installed C SDK (`#include <facade/…>` + `pkg-config facade-bind`):

```makefile
CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -O2

FACADE_HOME ?= $(HOME)/.facade
export PKG_CONFIG_PATH := $(FACADE_HOME)/lib/pkgconfig:$(PKG_CONFIG_PATH)

include ../../config.mk
CFLAGS  += -I$(FACADE_SDK_INC) $(shell pkg-config --cflags facade-bind)
LDFLAGS += $(shell pkg-config --libs facade-bind)

all: myapp

myapp: main.o
	$(CC) -o $@ $^ $(LDFLAGS)
```

Headers: `<facade/bind.h>`, `<facade/log.h>`, `<facade/wire.h>`, …
Widget/prop formal names: `<facade/reverse_opcodes.h>` → `widget_name()`, `property_name()`.
Refresh the SDK after header changes: `make -C bindings/c install`.

## Close protocol

When the user clicks X on the window, the three-body close protocol runs
(see `facade/src/broker/lifecycle/About.md` for the as-built map):

1. Face signals close toward facaded
2. Facaded notifies the app (`CMD_SURFACE_CLOSED` / remaining count)
3. Your app decides: exit or create a new surface
4. Face is released / previous face may respawn

Register the surface-closed / last-surface style callback your bind API
exposes. If `remaining == 0`, exit the loop and disconnect. Facaded has a
close grace timeout; if you do not respond, the broker finishes teardown.

When the app exits (BIND disconnect), facaded cleans up the session.

## Existing apps

| App | Purpose | Location |
|-----|---------|----------|
| hello | Minimal example | `apps/hello/` |
| countdown | Timer / multi-window demo | `apps/countdown/` |
| groucho | Admin/preference manager | `apps/groucho/` |
| fonzie | Font type assignment | `apps/fonzie/` |
| visage | Live face try + registry commit | `apps/visage/` |
| facade-wiz | Optional first-run wizard | `apps/facade-wiz/` |
| facade-acme | JSON-lines blueprint host | `apps/facade-acme/` |
| facaderade | pid-file facaded control | `apps/facaderade/` |

Per-app agent notes: each directory’s `plan.md`. Human index: `README.md`.
