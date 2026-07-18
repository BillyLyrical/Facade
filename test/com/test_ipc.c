#define _DEFAULT_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/epoll.h>

#include "ipc_server.h"
#include "ipc_client.h"
#include "../../facade/src/log.h"

static char SOCK_PATH[256];
#define MAX_EVENTS 16

static void run_server(void)
{
	ipc_server_t *srv = ipc_server_init(SOCK_PATH, 0);
	if (!srv) {
		fprintf(stderr, "server init failed: %s\n", ipc_err_str(-1));
		exit(1);
	}

	int epfd = epoll_create1(0);
	struct epoll_event ev;
	ev.events  = EPOLLIN;
	ev.data.fd = ipc_server_get_event_fd(srv);
	epoll_ctl(epfd, EPOLL_CTL_ADD, ev.data.fd, &ev);

	printf("server: listening on %s\n", SOCK_PATH);

	struct epoll_event events[MAX_EVENTS];
	for (;;) {
		int n = epoll_wait(epfd, events, MAX_EVENTS, -1);
		if (n < 0)
			break;

		for (int i = 0; i < n; i++) {
			ipc_event_t *evt = ipc_server_read_event(srv);
			if (!evt)
				continue;

			switch (evt->type) {
			case IPC_EVENT_CONNECT:
				printf("server: client %d connected\n",
				    evt->client_handle);
				break;
			case IPC_EVENT_DISCONNECT:
				printf("server: client %d disconnected\n",
				    evt->client_handle);
				ipc_event_free(evt);
				close(epfd);
				ipc_server_destroy(srv);
				return;
			case IPC_EVENT_MSG:
				printf("server: msg from client %d: %.*s\n",
				    evt->client_handle, (int) evt->len,
				    evt->data);
				const char *reply = "hello from server";
				ipc_server_send(srv, evt->client_handle,
				    reply, strlen(reply));
				break;
			}

			ipc_event_free(evt);
		}
	}

	close(epfd);
	ipc_server_destroy(srv);
}

static void run_client(void)
{
	usleep(100000);

	ipc_client_t *cli = ipc_client_connect(SOCK_PATH);
	if (!cli) {
		fprintf(stderr, "client connect failed\n");
		exit(1);
	}

	int epfd = epoll_create1(0);
	struct epoll_event ev;
	ev.events  = EPOLLIN;
	ev.data.fd = ipc_client_get_event_fd(cli);
	epoll_ctl(epfd, EPOLL_CTL_ADD, ev.data.fd, &ev);

	const char *msg = "hello from client";
	ipc_client_send(cli, msg, strlen(msg));
	printf("client: sent: %s\n", msg);

	struct epoll_event events[MAX_EVENTS];
	int count = 0;
	while (count < 1) {
		int n = epoll_wait(epfd, events, MAX_EVENTS, 1000);
		if (n <= 0)
			break;

		for (int i = 0; i < n; i++) {
			ipc_event_t *evt = ipc_client_read_event(cli);
			if (!evt)
				continue;

			if (evt->type == IPC_EVENT_MSG) {
				printf("client: recv: %.*s\n",
				    (int) evt->len, evt->data);
				count++;
			} else if (evt->type == IPC_EVENT_DISCONNECT) {
				printf("client: disconnected\n");
				count++;
			}

			ipc_event_free(evt);
		}
	}

	close(epfd);
	ipc_client_destroy(cli);
}

int main(int argc, char **argv)
{
	const char *home = getenv("HOME");
	if (!home) { fprintf(stderr, "HOME not set\n"); return 1; }
	snprintf(SOCK_PATH, sizeof(SOCK_PATH), "%s/test/tmp/ipc_test.sock", getenv("REPO") ? getenv("REPO") : ".");

	log_init(NULL);
	if (argc > 1 && strcmp(argv[1], "client") == 0) {
		run_client();
	} else {
		if (fork() == 0) {
			run_client();
			return 0;
		}
		run_server();
	}
	return 0;
}
