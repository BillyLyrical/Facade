#ifndef FACADE_SOCKET_H
#define FACADE_SOCKET_H

#include <stdint.h>

/* --- Self-pipe event abstraction --- */

typedef struct {
	int read_fd;
	int write_fd;
} event_pipe_t;

/* Create a self-pipe pair. Returns 0 on success, -1 on failure. */
int  event_pipe_init(event_pipe_t *ep);

/* Get the read fd (for poll/select). Returns -1 if not initialized. */
int  event_pipe_fd(const event_pipe_t *ep);

/* Write an event to the pipe (called from any thread). */
int  event_pipe_write(event_pipe_t *ep, const void *data, uint32_t len);

/* Read an event from the pipe (called from main thread). */
int  event_pipe_read(event_pipe_t *ep, void *data, uint32_t len);

/* Close both fds. */
void event_pipe_close(event_pipe_t *ep);

/* --- Signal handling --- */

/* Install SIGPIPE ignore. Call once at startup. */
void socket_ignore_sigpipe(void);

#endif /* FACADE_SOCKET_H */
