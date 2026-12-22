/* example_app.c — Minimal Facade app using libfacade-bind */

#include <facade/facade-bind.h>
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>

static volatile int running = 1;

static void on_signal(facade_bind_t *b, uint16_t surface_id, const char *name,
                      uint8_t type, const void *val,
                      uint16_t val_len, void *ud) {
	printf("signal s%u: %s\n", surface_id, name);
}

static void on_var(facade_bind_t *b, uint16_t surface_id, const char *name,
                   uint8_t type, const void *val,
                   uint16_t val_len, void *ud) {
	printf("var s%u: %s = %.*s\n", surface_id, name, val_len, (const char *)val);
}

static void on_crashed(facade_bind_t *b, void *ud) {
	printf("face crashed!\n");
	running = 0;
}

static void on_sigint(int sig) {
	(void)sig;
	running = 0;
}

int main(int argc, char **argv) {
	const char *uri = "unix:///home/user/.facade/sock/facaded.sock";
	const char *bp =
		"App[]\n"
		"  Window[ title(\"Example\") ]\n"
		"    Box[ orientation(\"vertical\") ]\n"
		"      Label[ text(\"Hello from C!\") ]\n"
		"      Button[ text(\"Click me\") onclick(\"click\") ]\n";

	if (argc > 1) uri = argv[1];
	if (argc > 2) bp = argv[2];

	signal(SIGINT, on_sigint);

	facade_bind_t *b = facade_bind_connect(uri);
	if (!b) {
		fprintf(stderr, "connect failed\n");
		return 1;
	}

	if (facade_bind_hello(b, "example-app", 0) != 0) {
		fprintf(stderr, "hello failed\n");
		facade_bind_disconnect(b);
		return 1;
	}

	if (facade_bind_register(b, bp) != 0) {
		fprintf(stderr, "register failed\n");
		facade_bind_disconnect(b);
		return 1;
	}

	facade_bind_on_var(b, "counter", on_var, NULL);
	facade_bind_on_var_all(b, on_var, NULL);
	facade_bind_on_signal(b, "click", on_signal, NULL);
	facade_bind_on_face_crashed(b, on_crashed, NULL);

	printf("connected, waiting for events...\n");

	while (running) {
		facade_bind_poll(b, 100);
		facade_bind_drain(b);
	}

	facade_bind_disconnect(b);
	return 0;
}
