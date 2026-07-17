/* socket.c */
/* Self-pipe event abstraction and signal helpers */

#include "socket.h"
#include <unistd.h>
#include <signal.h>
#include <stdint.h>

int event_pipe_init(event_pipe_t *ep) {
	if (!ep) return -1;
	ep->read_fd = -1;
	ep->write_fd = -1;
	int fds[2];
	if (pipe(fds) != 0) return -1;
	ep->read_fd = fds[0];
	ep->write_fd = fds[1];
	return 0;
}

int event_pipe_fd(const event_pipe_t *ep) {
	return ep ? ep->read_fd : -1;
}

int event_pipe_write(event_pipe_t *ep, const void *data, uint32_t len) {
	if (!ep || ep->write_fd < 0) return -1;
	const uint8_t *p = (const uint8_t *)data;
	uint32_t total = 0;
	while (total < len) {
		ssize_t n = write(ep->write_fd, p + total, len - total);
		if (n <= 0) return -1;
		total += (uint32_t)n;
	}
	return 0;
}

int event_pipe_read(event_pipe_t *ep, void *data, uint32_t len) {
	if (!ep || ep->read_fd < 0) return -1;
	uint8_t *p = (uint8_t *)data;
	uint32_t total = 0;
	while (total < len) {
		ssize_t n = read(ep->read_fd, p + total, len - total);
		if (n <= 0) return -1;
		total += (uint32_t)n;
	}
	return 0;
}

void event_pipe_close(event_pipe_t *ep) {
	if (!ep) return;
	if (ep->read_fd >= 0) { close(ep->read_fd); ep->read_fd = -1; }
	if (ep->write_fd >= 0) { close(ep->write_fd); ep->write_fd = -1; }
}

void socket_ignore_sigpipe(void) {
	signal(SIGPIPE, SIG_IGN);
}
