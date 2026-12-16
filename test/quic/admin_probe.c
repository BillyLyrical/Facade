/* admin_probe.c — N3: HELLO with HELLO_FLAG_ADMIN + admin cmd over bind UDS.
 * Prints broker replies; exit 0 if probe ran (assertions live in test_auth.sh). */
#include "ipc_client.h"
#include "wire.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <poll.h>

static void pack_str_append(uint8_t *buf, size_t *len, const char *s) {
	size_t n = strlen(s);
	buf[*len] = (uint8_t)(n & 0xFF);
	buf[*len + 1] = (uint8_t)((n >> 8) & 0xFF);
	memcpy(buf + *len + 2, s, n);
	*len += 2 + n;
}

static int send_frame(ipc_client_t *cli, uint8_t cmd, const uint8_t *pay, size_t plen) {
	uint8_t hdr[4] = { cmd, 0, 0, 0 };
	uint8_t *msg = malloc(4 + plen);
	if (!msg) return -1;
	memcpy(msg, hdr, 4);
	if (plen) memcpy(msg + 4, pay, plen);
	int rc = ipc_client_send(cli, msg, 4 + plen);
	free(msg);
	return rc;
}

static void drain(ipc_client_t *cli, const char *tag) {
	/* brief poll for replies */
	for (int i = 0; i < 10; i++) {
		struct pollfd pfd = { .fd = ipc_client_get_event_fd(cli), .events = POLLIN };
		if (poll(&pfd, 1, 50) <= 0) break;
		ipc_event_t *evt = ipc_client_read_event(cli);
		if (!evt) break;
		if (evt->type == IPC_EVENT_MSG && evt->len >= 4) {
			const uint8_t *p = (const uint8_t *)evt->data;
			printf("%s cmd=0x%02x len=%zu", tag, p[0], (size_t)evt->len);
			for (size_t j = 4; j < evt->len && j < 20; j++)
				printf(" %02x", p[j]);
			printf("\n");
		} else if (evt->type == IPC_EVENT_DISCONNECT) {
			printf("%s disconnect\n", tag);
			ipc_event_free(evt);
			break;
		}
		ipc_event_free(evt);
	}
}

int main(int argc, char **argv) {
	if (argc < 2) {
		fprintf(stderr, "usage: admin_probe unix:///path/facaded.sock\n");
		return 2;
	}
	ipc_client_t *cli = ipc_client_connect(argv[1]);
	if (!cli) {
		fprintf(stderr, "connect failed: %s\n", argv[1]);
		return 1;
	}

	/* HELLO: name="ctl", flags=HELLO_FLAG_ADMIN */
	uint8_t pay[64];
	size_t plen = 0;
	pack_str_append(pay, &plen, "ctl");
	pay[plen++] = HELLO_FLAG_ADMIN;
	if (send_frame(cli, CMD_HELLO, pay, plen) != 0) {
		fprintf(stderr, "send HELLO failed\n");
		ipc_client_destroy(cli);
		return 1;
	}
	drain(cli, "hello");

	/* CMD_STATE_SESSIONS — admin/state range; rejected if not admin */
	if (send_frame(cli, CMD_STATE_SESSIONS, NULL, 0) != 0) {
		fprintf(stderr, "send STATE_SESSIONS failed\n");
	} else {
		drain(cli, "state");
	}

	ipc_client_destroy(cli);
	return 0;
}
