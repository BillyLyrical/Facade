# Thread Safety — Making libmasque-bind Concurrent

> Status: Proposal
> Date: 2026-07-13
> Needed by: `session_model.md` Phase 4 (light mode)

## Why this matters

`session_model.md` introduces light mode: one app process serves N
users, each with their own surface. That app might process signals
from multiple surfaces concurrently, or have a worker thread sending
var updates while the event loop receives.

Without thread safety, concurrent calls to the bind library crash.

## Current state

| Component | Thread-safe? | Notes |
|-----------|-------------|-------|
| libnng | Yes | NNG handles internal locking |
| ipc_client | Mostly | Send is thread-safe (NNG). Recv via pipe (atomic). |
| ipc_server | Mostly | Send is thread-safe. Handle map has nng_mtx. |
| **libmasque-bind** | **No** | Mutable state unprotected. |
| libmasque-face | No | Not a priority (facades are single-threaded). |

## The problem

### Mutable state

```c
struct masque_bind {
    ipc_client_t *conn;              // modified during setup/teardown
    ipc_client_t *face_conn;         // modified during handoff
    uint32_t session_id;             // modified during handshake
    uint16_t surface_id;             // modified during handoff
    bind_state_t state;              // modified during lifecycle
    bind_signal_entry_t signals[64]; // modified by on_signal()
    int signal_count;
    bind_var_entry_t vars[64];       // modified by on_var()
    int var_count;
    // callback pointers
    masque_face_crashed_fn on_face_crashed;
    masque_disconnected_fn on_disconnected;
    masque_ack_fn on_ack;
    masque_state_fn on_state;
};
```

### Race conditions

**Concurrent sends:**
```
Thread A: masque_bind_send_var_int(b, "count", 1)
Thread B: masque_bind_send_var_int(b, "count", 2)
```
Both read `b->face_conn` and `b->surface_id` without protection.
If one thread disconnects while another sends, the pointer is NULL'd
mid-use.

**Send during receive (deadlock with simple mutex):**
```
Thread A (event loop): poll() → recv_one() → dispatch_var()
    → callback: on_var() → send_var()  // wants send lock
Thread B (app logic): send_var()        // holds send lock
```
If Thread A holds a lock and calls a callback that tries to send,
and Thread B already holds the same lock, deadlock.

**Concurrent callback registration:**
```
Thread A: on_signal(b, "click", handler1, NULL)  // reads signal_count
Thread B: on_signal(b, "hover", handler2, NULL)  // reads signal_count
```
Both read `signal_count` as 5, both write to `signals[5]`, both
increment to 6. One entry is lost.

## Solution: Separate send/receive locks

Two locks: `send_lock` protects send operations, `recv_lock` protects
receive and dispatch.

```c
struct masque_bind {
    pthread_mutex_t send_lock;
    pthread_mutex_t recv_lock;
    // ... existing fields ...
};
```

### Lock order

```
recv_lock → send_lock (never reversed)
```

This is enforced by:
- `masque_bind_poll()` acquires recv_lock, callbacks acquire send_lock
- Lifecycle functions acquire recv_lock for state, send_lock for IPC
- Never hold both locks simultaneously from the same path

### What each lock protects

**send_lock:**
- `send_to_face()` — reads `b->face_conn`, `b->surface_id`
- `send_admin_cmd()` — reads `b->conn`
- All `masque_bind_send_*()` and `masque_bind_cmd_*()` wrappers

**recv_lock:**
- `recv_one()` — reads from IPC, modifies `b->state`
- `dispatch_signal()` — iterates `b->signals[]`
- `dispatch_var()` — iterates `b->vars[]`
- `auto_connect_face()` — modifies `b->face_conn`, `b->state`
- `masque_bind_poll()`, `masque_bind_drain()`
- Callback registration (`on_signal`, `on_var`, etc.)

### Why callbacks can send

The common pattern is: receive → callback → send. Thread A holds
recv_lock, calls a callback, callback calls send_var(), which acquires
send_lock. This is safe because send_lock is not held during receive.

```
Thread A: recv_lock held → dispatch → callback → send_var() → send_lock
Thread B: send_var() → send_lock (waits for Thread A's callback to finish)
```

No deadlock. The lock hierarchy is always recv → send.

## Implementation

### Add locks to struct

```c
// bind_internal.h
struct masque_bind {
    pthread_mutex_t send_lock;
    pthread_mutex_t recv_lock;
    // ... existing fields unchanged ...
};
```

### Init in connect, destroy in disconnect

```c
// bind.c — masque_bind_connect()
pthread_mutex_init(&b->send_lock, NULL);
pthread_mutex_init(&b->recv_lock, NULL);

// bind.c — masque_bind_disconnect()
pthread_mutex_destroy(&b->send_lock);
pthread_mutex_destroy(&b->recv_lock);
```

### Wrap send operations

```c
int masque_bind_send_var(masque_bind_t *b, const char *name,
                         uint8_t type, const void *val) {
    if (!b) return MASQUE_BIND_ERR_CONN;
    pthread_mutex_lock(&b->send_lock);
    int rc = send_to_face(b, MSG_FACE_VAR, name, type, val);
    pthread_mutex_unlock(&b->send_lock);
    return rc;
}
```

Same pattern for all `masque_bind_send_*()` and `masque_bind_cmd_*()`.

### Wrap receive operations

```c
int masque_bind_poll(masque_bind_t *b, int timeout_ms) {
    // ... poll() without lock — just waits for fd readiness ...
    int n = poll(fds, nfds, timeout_ms);
    if (n <= 0) return n;

    pthread_mutex_lock(&b->recv_lock);
    // ... recv_one() and dispatch with lock held ...
    pthread_mutex_unlock(&b->recv_lock);
    return result;
}
```

### Wrap callback registration

```c
int masque_bind_on_signal(masque_bind_t *b, const char *name,
                          masque_signal_fn fn, void *ud) {
    pthread_mutex_lock(&b->recv_lock);
    // ... modify b->signals[] ...
    pthread_mutex_unlock(&b->recv_lock);
    return 0;
}
```

### Wrap lifecycle functions

```c
int masque_bind_hello(masque_bind_t *b, const char *app_name, int is_admin) {
    // Build message (no lock — local variables)

    // Send
    pthread_mutex_lock(&b->send_lock);
    int rc = ipc_client_send(b->conn, msg, msg_len);
    pthread_mutex_unlock(&b->send_lock);

    // Update state
    if (rc == 0) {
        pthread_mutex_lock(&b->recv_lock);
        b->state = BIND_WAITING_FACE;
        pthread_mutex_unlock(&b->recv_lock);
    }
    return rc == 0 ? 0 : MASQUE_BIND_ERR_SEND;
}
```

## Testing

### Stress test

```c
// test_threaded.c
#define NUM_THREADS 4
#define NUM_SENDS 10000

void *sender_thread(void *arg) {
    for (int i = 0; i < NUM_SENDS; i++)
        masque_bind_send_var_int(b, "count", i);
    return NULL;
}

int main(void) {
    b = masque_bind_connect("unix:///tmp/test.sock");
    // ... setup ...

    pthread_t threads[NUM_THREADS];
    for (int i = 0; i < NUM_THREADS; i++)
        pthread_create(&threads[i], NULL, sender_thread, NULL);

    while (send_count < NUM_THREADS * NUM_SENDS)
        masque_bind_poll(b, 100);

    for (int i = 0; i < NUM_THREADS; i++)
        pthread_join(threads[i], NULL);
}
```

### Helgrind

```bash
valgrind --tool=helgrind ./test_threaded
```

Checks for data races, deadlocks, lock ordering violations.

## Performance

Each lock/unlock is ~20ns. Operations take microseconds. Contention
is unlikely — the typical pattern is one event loop thread plus
occasional sends from app logic. Two locks means senders don't block
receivers.

## Summary

| Approach | Complexity | Deadlock-safe | API change |
|----------|-----------|---------------|------------|
| Recursive mutex | Low | Yes | None |
| **Separate locks** | **Medium** | **Yes** | **None** |
| Send queue | High | Yes | Major |
| Lock-free | Very high | Yes | Major |

**Recommendation: Separate locks.** Clean design, no recursive mutex,
callbacks can send directly, minimal API change.
