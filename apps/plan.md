# apps/ — How to Write a Facade App

## What is a facade app?

A facade app is a C program that connects to facaded via the BIND socket,
registers a blueprint, and communicates with a face through signals and
vars. Facaded owns the DB, the config, and the spawning. Your app just
handles logic.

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

When the user clicks X on the window, the three-body close protocol runs:

1. Face sends `CMD_CLOSE` to facaded
2. Facaded sends `LAST_SURFACE` to your app
3. Your app decides: exit or create a new surface
4. Facaded sends `CLOSE_ACK` to the face

You **must** register an `on_last_surface` callback. Without it, the
message is silently dropped and your app stays alive with no window.

```c
static void on_last_surface(facade_bind_t *b, uint16_t surface_id,
                            uint32_t running, void *ud) {
    (void)b; (void)running; (void)ud;
    log_info("app: LAST_SURFACE surface=%u running=%u", surface_id, running);
    g_running = 0;
}

/* In main, before the event loop: */
facade_bind_on_last_surface(bind, on_last_surface, NULL);
```

If `running > 0`, other surfaces are still open — your app can keep going.
If `running == 0`, this was the last surface — exit.

Facaded has a 5-second timeout. If your app doesn't respond, facaded
sends `CLOSE_ACK` anyway and the face exits.

When the app exits (BIND disconnect), facaded cleans up the session.

## Existing apps

| App | Purpose | Location |
|-----|---------|----------|
| groucho | Admin/preference manager | `apps/groucho/` |
