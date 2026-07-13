# IPC Layer Serendipities

The IPC layer is a message pipe. It doesn't parse messages, doesn't
know about the wire protocol, doesn't manage sessions. It just
delivers bytes reliably between two endpoints. This minimal
responsibility gives us things we didn't design for.

## Everything is a file descriptor

The server exposes an fd. The client exposes an fd. poll() works on
both. The event loop is trivial:

```c
int fd = ipc_server_get_event_fd(srv);
struct pollfd pfd = { .fd = fd, .events = POLLIN };
poll(&pfd, 1, timeout_ms);
```

This means any fd-producing thing can be integrated into the event
loop. Sockets, pipes, eventfd, inotify, timerfd, signalfd, device
files. If it has an fd, it can participate.

The QUIC transport uses a self-pipe: picoquic's callback writes a
byte to a pipe, the event loop polls the pipe's read end. Same
pattern. Same poll() call. The event loop doesn't know or care
which transport produced the fd.

## The self-pipe trick

NNG's recv thread writes to a pipe when a message arrives. The event
loop reads from the pipe. Writes are atomic (≤PIPE_BUF = 4096 bytes
on Linux). No locking needed on the read side.

```
NNG recv thread:  write(pipe_fd, &byte, 1)  → atomic, no lock
Event loop:       poll(pipe_fd) → read → dispatch  → no lock
```

This bridges NNG's threaded model into our single-threaded event
loop. The pipe is the synchronization primitive. One byte = one
event. The event loop wakes up, reads the byte, processes the event.

## Opaque client handles

Client connections are identified by integer handles. The IPC layer
assigns handles sequentially. The application uses handles to send
messages and identify clients.

```c
ipc_server_send(srv, client_handle, data, len);
```

The handle is an index into an internal map. O(1) lookup. No string
keys, no UUIDs, no connection objects to manage. Just an int.

This maps directly to our indexed array dispatch in the broker.
session_id → session array. surface_id → surface array. face_handle
→ face array. All O(1). All because the IPC layer gives us integers.

## SO_PEERCRED — kernel-enforced identity

On UDS, the kernel provides the connecting process's PID, UID, and
GID via SO_PEERCRED. No authentication handshake. No tokens. No
passwords. The kernel says "this connection is from PID 12345, UID
1000." That's it.

```c
ipc_server_get_peer_pid(srv, handle, &pid);
// pid = 12345, guaranteed by the kernel
```

This is how we compute app identity: read `/proc/{pid}/exe`, hash
it, get `name=hash[0:8]`. The kernel enforces this. The app can't
lie about its PID.

For remote transports (QUIC, SSH), identity comes from the auth
layer (certificates, keys). The IPC layer reports -1 for PID, and
the auth layer handles it. Different mechanism, same result.

## Binary framing by length

NNG frames messages by length. Each message is a self-contained blob
with a known size. No delimiters, no escaping, no partial reads.

```
NNG delivers: [4 bytes: length] [N bytes: message]
Application receives: complete message, every time
```

No message fragmentation. No reassembly. No "read more bytes to
complete the message." The IPC layer handles all of that. The
application gets complete messages or nothing.

This makes parsing trivial. Read the message. Parse from byte 0.
No buffering, no state machines, no edge cases.

## Broadcast is free

```c
ipc_server_broadcast(srv, data, len);
```

One call sends to all connected clients. The IPC layer handles the
fan-out. The application doesn't maintain a client list, doesn't
iterate, doesn't handle partial failures.

For the relay mesh, this is the foundation. The broker broadcasts
var updates to all connected facades. One call. The IPC layer does
the rest.

## Disconnect detection is immediate

When a client disconnects, poll() returns POLLHUP or POLLERR on the
server's event fd. The next `ipc_server_read_event()` returns
`IPC_EVENT_DISCONNECT` with the client handle.

No polling for liveness. No heartbeat. No timeout. The kernel
detects the disconnect (socket close, process exit, network drop)
and signals it through the fd.

This is how crash recovery works: the face process dies, the kernel
detects the socket close, the IPC layer delivers DISCONNECT, the
broker spawns a new face. All automatic, all immediate.

## The event model is simple

Three event types. That's the entire IPC API surface:

```c
IPC_EVENT_MSG       // message received
IPC_EVENT_CONNECT   // new client connected
IPC_EVENT_DISCONNECT // client disconnected
```

No partial messages. No flow control. No backpressure. No
multiplexing. No prioritization. Just: here's a message, here's a
connect, here's a disconnect.

The complexity lives in the wire protocol (which messages mean what)
and the transport layer (how bytes get from A to B). The IPC layer
is the thin middle. It's simple because it doesn't need to be
complex.

## Thread safety is built in

NNG handles internal locking. `ipc_server_send()` and
`ipc_client_send()` are thread-safe (NNG serializes concurrent
sends). The recv thread writes to a pipe (atomic). The event loop
reads from the pipe (single thread).

The IPC layer doesn't need our application-level locking. The
thread safety concerns in `libmasque-bind` are about the bind
library's mutable state, not the IPC layer.

## The IPC layer is replaceable

The IPC layer has 12 functions:

```
Server: init, send, broadcast, get_event_fd, read_event, get_peer_pid, destroy
Client: connect, send, get_event_fd, read_event, destroy
```

Implement these 12 functions for any transport, and the transport
works with everything. The transport abstraction in `transport.h`
is just these 12 functions as a vtable.

NNG implements them for UDS. picoquic implements them for QUIC.
SSH would implement them for SSH tunnels. WebSocket would implement
them for browser connections. Same 12 functions. Same everything.

## The wire protocol is invisible

The IPC layer carries opaque bytes. It doesn't know about message
types, surface IDs, opcodes, or payloads. The wire protocol is
invisible to it.

This means:
- **Change the wire protocol without touching the IPC layer**
- **Test the wire protocol with any transport**
- **Debug the wire protocol independently of transport**
- **Add new message types without IPC changes**

The IPC layer is a pipe. The wire protocol flows through it. They
don't know about each other. This separation is the foundation of
the entire architecture.
