/*
 * test/quic/test_quic.c — Minimal test for QUIC transport layer
 *
 * Tests:
 * 1. Server init with quic:// URI
 * 2. Client connect
 * 3. Client → Server message
 * 4. Server → Client reply
 * 5. Disconnect
 *
 * Run: make -C facade/src/com test_quic && test/quic/test_quic
 *   or: make -C test/quic
 */

#include "com/transport.h"
#include "log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/epoll.h>
#include <sys/wait.h>

#define TEST_URI    "quic://127.0.0.1:4433"
#define TEST_MSG    "hello from client"
#define TEST_REPLY  "hello from server"

#define SERVER_CERT  "certs/cert.pem"
#define SERVER_KEY   "certs/key.pem"

static int test_server(void)
{
	printf("[server] init %s\n", TEST_URI);
	printf("[server] cert=%s\n", SERVER_CERT);

	setenv("FACADE_QUIC_CERT", SERVER_CERT, 1);
	setenv("FACADE_QUIC_KEY", SERVER_KEY, 1);

	const facade_server_ops_t *ops = transport_server_ops(TEST_URI);
	if (!ops) {
		fprintf(stderr, "FAIL: no server ops for %s\n", TEST_URI);
		return 1;
	}

	facade_transport_t t = { .server_ops = ops };
	int rv = ops->server_init(&t, TEST_URI, 0);
	if (rv != 0) {
		fprintf(stderr, "FAIL: server_init returned %d\n", rv);
		return 1;
	}

	int efd = ops->server_get_event_fd(&t);
	printf("[server] listening, efd=%d\n", efd);

	/* Wait for client connect */
	struct epoll_event ev = { .events = EPOLLIN, .data.fd = efd };
	int ep = epoll_create1(0);
	epoll_ctl(ep, EPOLL_CTL_ADD, efd, &ev);

	for (;;) {
		struct epoll_event events[1];
		int n = epoll_wait(ep, events, 1, 5000);
		if (n <= 0) {
			fprintf(stderr, "FAIL: server timeout waiting for client\n");
			ops->server_destroy(&t);
			close(ep);
			return 1;
		}

		ipc_event_t *evt = ops->server_read_event(&t);
		if (!evt)
			continue;

		if (evt->type == IPC_EVENT_CONNECT) {
			printf("[server] client connected, handle=%d\n",
			    evt->client_handle);
			ipc_event_free(evt);
			continue;
		}

		if (evt->type == IPC_EVENT_MSG) {
			printf("[server] recv: %.*s\n", (int) evt->len, evt->data);

			/* Send reply */
			rv = ops->server_send(&t, evt->client_handle,
			    TEST_REPLY, strlen(TEST_REPLY));
			printf("[server] send reply: rv=%d\n", rv);

			ipc_event_free(evt);
			break;
		}

		ipc_event_free(evt);
	}

	/* Wait for disconnect */
	for (;;) {
		struct epoll_event events[1];
		int n = epoll_wait(ep, events, 1, 2000);
		if (n <= 0)
			break;

		ipc_event_t *evt = ops->server_read_event(&t);
		if (!evt)
			continue;

		if (evt->type == IPC_EVENT_DISCONNECT) {
			printf("[server] client disconnected, handle=%d\n",
			    evt->client_handle);
			ipc_event_free(evt);
			break;
		}
		ipc_event_free(evt);
	}

	ops->server_destroy(&t);
	close(ep);
	printf("[server] done\n");
	return 0;
}

static int test_client(int expect_reply)
{
	printf("[client] connect %s\n", TEST_URI);

	const facade_client_ops_t *ops = transport_client_ops(TEST_URI);
	if (!ops) {
		fprintf(stderr, "FAIL: no client ops for %s\n", TEST_URI);
		return 1;
	}

	facade_transport_t t = { .client_ops = ops };
	int rv = ops->client_connect(&t, TEST_URI);
	if (rv != 0) {
		fprintf(stderr, "FAIL: client_connect returned %d\n", rv);
		return 1;
	}

	int efd = ops->client_get_event_fd(&t);
	printf("[client] connected, efd=%d\n", efd);

	/* Wait for connection ready */
	struct epoll_event ev = { .events = EPOLLIN, .data.fd = efd };
	int ep = epoll_create1(0);
	epoll_ctl(ep, EPOLL_CTL_ADD, efd, &ev);

	{
		struct epoll_event events[1];
		int n = epoll_wait(ep, events, 1, 5000);
		if (n <= 0) {
			fprintf(stderr, "FAIL: client timeout waiting for ready\n");
			ops->client_destroy(&t);
			close(ep);
			return 1;
		}
		ipc_event_t *evt = ops->client_read_event(&t);
		if (evt) {
			printf("[client] got event type=%d\n", evt->type);
			ipc_event_free(evt);
		}
	}

	/* Send message */
	rv = ops->client_send(&t, TEST_MSG, strlen(TEST_MSG));
	printf("[client] send: rv=%d\n", rv);

	/* Optional reply (loopback test server echoes; facaded does not). */
	if (expect_reply) {
		struct epoll_event events[1];
		int n = epoll_wait(ep, events, 1, 5000);
		if (n <= 0) {
			fprintf(stderr, "FAIL: client timeout waiting for reply\n");
			ops->client_destroy(&t);
			close(ep);
			return 1;
		}
		ipc_event_t *evt = ops->client_read_event(&t);
		if (evt && evt->type == IPC_EVENT_MSG) {
			printf("[client] recv reply: %.*s\n", (int) evt->len,
			    evt->data);
			ipc_event_free(evt);
		}
	}

	/* Disconnect */
	ops->client_destroy(&t);
	close(ep);
	printf("[client] done\n");
	return 0;
}

int main(int argc, char **argv)
{
	/* QUIC ops are host-linked, not compiled into the transport table
	 * (see com/transport.c). */
	extern const facade_server_ops_t quic_server_ops;
	extern const facade_client_ops_t quic_client_ops;
	transport_register(&quic_server_ops, &quic_client_ops);

	/* Client-only: talk to an already-running server (e.g. facaded
	 * --quic-listen). N1: connect+send is enough — no echo expected. */
	if (argc > 1 && strcmp(argv[1], "client") == 0) {
		printf("=== QUIC Client-Only ===\n\n");
		return test_client(0);
	}

	printf("=== QUIC Transport Test ===\n\n");

	/* Fork: parent = server, child = client */
	pid_t pid = fork();
	if (pid < 0) {
		perror("fork");
		return 1;
	}

	if (pid == 0) {
		/* Child: wait for server to start, then run client */
		sleep(1);
		return test_client(1);
	}

	/* Parent: run server */
	int server_rv = test_server();

	/* Wait for child */
	int status;
	waitpid(pid, &status, 0);

	int client_rv = WIFEXITED(status) ? WEXITSTATUS(status) : 1;

	printf("\n=== Results ===\n");
	printf("Server: %s\n", server_rv == 0 ? "PASS" : "FAIL");
	printf("Client: %s\n", client_rv == 0 ? "PASS" : "FAIL");

	return (server_rv == 0 && client_rv == 0) ? 0 : 1;
}
