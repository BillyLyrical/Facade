/* example_app.c — Minimal Masque app using libmasque-bind */

#include <masque/masque-bind.h>
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>

static volatile int running = 1;

static void on_signal(masque_bind_t *b, const char *name,
                       uint8_t type, const void *val,
                       uint16_t val_len, void *ud) {
	printf("signal: %s\n", name);
}

static void on_var(masque_bind_t *b, const char *name,
                    uint8_t type, const void *val,
                    uint16_t val_len, void *ud) {
	printf("var: %s = %.*s\n", name, val_len, (const char *)val);
}

static void on_crashed(masque_bind_t *b, void *ud) {
	printf("face crashed!\n");
	running = 0;
}

static void on_sigint(int sig) {
	(void)sig;
	running = 0;
}

int main(int argc, char **argv) {
	const char *uri = "unix:///home/user/.masque/sock/bind.sock";
	const char *bp =
		"App[]\n"
		"  Window[ title(\"Example\") ]\n"
		"    Box[ orientation(\"vertical\") ]\n"
		"      Label[ text(\"Hello from C!\") ]\n"
		"      Button[ text(\"Click me\") signal(\"click\") ]\n";

	if (argc > 1) uri = argv[1];
	if (argc > 2) bp = argv[2];

	signal(SIGINT, on_sigint);

	masque_bind_t *b = masque_bind_connect(uri);
	if (!b) {
		fprintf(stderr, "connect failed\n");
		return 1;
	}

	if (masque_bind_hello(b, "example-app", 0) != 0) {
		fprintf(stderr, "hello failed\n");
		masque_bind_disconnect(b);
		return 1;
	}

	if (masque_bind_register(b, bp, NULL) != 0) {
		fprintf(stderr, "register failed\n");
		masque_bind_disconnect(b);
		return 1;
	}

	masque_bind_on_var(b, "counter", on_var, NULL);
	masque_bind_on_var_all(b, on_var, NULL);
	masque_bind_on_signal(b, "click", on_signal, NULL);
	masque_bind_on_face_crashed(b, on_crashed, NULL);

	printf("connected, waiting for events...\n");

	while (running) {
		masque_bind_poll(b, 100);
		masque_bind_drain(b);
	}

	masque_bind_disconnect(b);
	return 0;
}
