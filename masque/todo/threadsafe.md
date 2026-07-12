# Thread Safety in Masque

Analysis of thread-safety across the Masque stack. Current status,
problems, and options for making `libmasque-bind` thread-safe.

## Current State

| Component | Thread-safe? | Notes |
|-----------|-------------|-------|
| `libnng` | Yes | NNG handles internal locking for `nng_send`/`nng_recvmsg` |
| `ipc_client` | Mostly | Send is thread-safe (NNG). Recv thread writes to pipe (atomic). Read from pipe is atomic. |
| `ipc_server` | Mostly | Send is thread-safe (NNG). Recv thread writes to pipe. Handle map protected by `nng_mtx`. |
| `libmasque-bind` | **No** | Mutable state unprotected. Callbacks modify shared arrays. |
| `libmasque-face` | **No** | Similar issues to bind. Not a priority (facades are single-threaded). |
| `masqued` | N/A | Single process, event-driven. Not relevant. |

## The Problem: libmasque-bind

### Mutable State

```c
struct masque_bind {
    ipc_client_t *conn;        // modified during setup/teardown
    ipc_client_t *face_conn;   // modified during handoff

    uint32_t session_id;       // modified during handshake
    uint16_t surface_id;       // modified during handoff
    bind_state_t state;        // modified during lifecycle

    bind_signal_entry_t signals[64];  // modified by on_signal()
    int signal_count;                  // modified by on_signal()

    bind_var_entry_t vars[64];        // modified by on_var()
    int var_count;                     // modified by on_var()

    // callback pointers — modified by on_*() registration
    masque_face_crashed_fn on_face_crashed;
    masque_disconnected_fn on_disconnected;
    masque_ack_fn on_ack;
    masque_state_fn on_state;
};
```

### Race Conditions

**1. Concurrent sends**

```
Thread A: masque_bind_send_var_int(b, "count", 1)
Thread B: masque_bind_send_var_int(b, "count", 2)
```

Both call `send_to_face()` → `ipc_client_send()`. NNG serialises the
actual socket writes, but both threads read `b->face_conn` and
`b->surface_id` without protection. If one thread calls `disconnect`
while another sends, the pointer is NULL'd mid-use.

**2. Send during receive (deadlock with simple mutex)**

```
Thread A (event loop): masque_bind_poll() → recv_one() → dispatch_var()
    → callback: on_var() → masque_bind_send_var_int()  // wants send lock
Thread B (app logic): masque_bind_send_var_int()        // holds send lock
```

If Thread A holds a lock and calls a callback that tries to send,
and Thread B already holds the same lock, deadlock.

**3. Concurrent callback registration**

```
Thread A: masque_bind_on_signal(b, "click", handler1, NULL)  // reads signal_count
Thread B: masque_bind_on_signal(b, "hover", handler2, NULL)  // reads signal_count
```

Both read `b->signal_count` as 5, both write to `signals[5]`,
both increment to 6. One entry is lost.

**4. Callback registration during dispatch**

```
Thread A: masque_bind_poll() → dispatch_signal() → iterating b->signals[]
Thread B: masque_bind_on_signal() → modifying b->signals[]
```

Thread A reads a partially-written entry. Undefined behaviour.

### What the IPC Layer Already Handles

The IPC layer (`ipc_client.c`) is almost thread-safe:

- `ipc_client_send()` calls `nng_send()` — NNG serialises concurrent sends
- `ipc_client_read_event()` reads from a pipe — `read()` on a pipe is atomic for ≤PIPE_BUF bytes
- The recv thread writes to the pipe — `write()` on a pipe is atomic for ≤PIPE_BUF bytes
- `nng_init()` has a static guard (`static int nng_inited`) — technically a race, but benign (idempotent)

The IPC layer does not need a mutex. The bind layer does.

## Options for Making libmasque-bind Thread-Safe

### Option 1: Recursive Mutex

Add `pthread_mutex_t lock` to `masque_bind`, use `PTHREAD_MUTEX_RECURSIVE`.

```c
struct masque_bind {
    pthread_mutex_t lock;
    // ... existing fields ...
};

// In connect():
pthread_mutexattr_t attr;
pthread_mutexattr_init(&attr);
pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
pthread_mutex_init(&b->lock, &attr);
pthread_mutexattr_destroy(&attr);

// Every public function:
int masque_bind_send_var(masque_bind_t *b, const char *name,
                         uint8_t type, const void *val) {
    if (!b) return MASQUE_BIND_ERR_CONN;
    pthread_mutex_lock(&b->lock);
    int rc = send_to_face(b, MSG_FACE_VAR, name, type, val);
    pthread_mutex_unlock(&b->lock);
    return rc;
}

// Callbacks can send because mutex is reentrant:
// Thread A holds lock → dispatch_signal() → callback → send_var() → re-enters lock
```

**Pros:**
- Simple to implement — add lock/unlock to each public function
- Callbacks can send (reentrant)
- No deadlock with the common "receive → callback → send" pattern

**Cons:**
- Recursive mutexes are considered a code smell (hide design issues)
- Lock contention on every operation (though operations are fast)
- Debugging is harder — lock hierarchy is implicit

**Performance:** Negligible. Each lock/unlock is ~20ns on modern hardware.
Operations take microseconds. Contention is unlikely (single event loop
thread + occasional sends from app logic).

### Option 2: Separate Send/Receive Locks

Two locks: `send_lock` protects send operations, `recv_lock` protects
receive and dispatch.

```c
struct masque_bind {
    pthread_mutex_t send_lock;   // protects send_to_face, send_admin_cmd
    pthread_mutex_t recv_lock;   // protects recv_one, dispatch, callback arrays
    // ... existing fields ...
};

// Send operations:
int masque_bind_send_var(...) {
    pthread_mutex_lock(&b->send_lock);
    int rc = send_to_face(b, ...);
    pthread_mutex_unlock(&b->send_lock);
    return rc;
}

// Receive operations:
int masque_bind_poll(masque_bind_t *b, int timeout_ms) {
    // ... poll ...
    pthread_mutex_lock(&b->recv_lock);
    int rc = recv_one(b, b->conn);
    pthread_mutex_unlock(&b->recv_lock);
    return rc;
}

// Callbacks can send because send_lock is not held during recv:
// Thread A holds recv_lock → dispatch_signal() → callback → send_var() → acquires send_lock
```

**Pros:**
- No recursive mutex needed
- Clear lock hierarchy: recv_lock → send_lock (never reversed)
- No deadlock with the common pattern
- Separate concerns: send path and recv path are independent

**Cons:**
- More code — two locks instead of one
- Callback registration needs its own lock (or shares recv_lock)
- Slightly more complex to reason about

**Performance:** Same as recursive mutex. Two locks means less contention
(senders don't block receivers).

### Option 3: Single Lock, Non-Recursive, with Careful Design

Single mutex, but restructure the code so callbacks never send directly.
Instead, callbacks queue sends for later execution.

```c
struct masque_bind {
    pthread_mutex_t lock;
    // ... existing fields ...

    // Send queue (callbacks push here, event loop drains)
    send_queue_entry_t send_queue[256];
    int send_queue_head;
    int send_queue_tail;
};

// Callbacks queue sends:
int masque_bind_queue_var(masque_bind_t *b, const char *name,
                          uint8_t type, const void *val) {
    pthread_mutex_lock(&b->lock);
    // ... enqueue ...
    pthread_mutex_unlock(&b->lock);
    return 0;
}

// Event loop drains queue:
int masque_bind_poll(masque_bind_t *b, int timeout_ms) {
    // ... poll and dispatch (with lock) ...
    // ... drain send queue (with lock) ...
}
```

**Pros:**
- No recursive mutex
- No deadlock possible (callbacks never acquire the lock while it's held)
- Deterministic execution order (sends happen after dispatch)

**Cons:**
- Major API change — callbacks can't send directly
- Added complexity (send queue management)
- Breaks existing code that sends from callbacks

**Performance:** Slightly better (batch sends), but adds latency (sends
are deferred to next poll).

### Option 4: Lock-Free with Atoms

Use atomic operations for state transitions, lock-free queues for sends.

**Pros:**
- Maximum performance
- No locks, no deadlocks

**Cons:**
- Complex to implement correctly
- Hard to debug
- Overkill for this use case (bind operations are not hot paths)

**Not recommended.** The complexity far exceeds the performance benefit.

## Recommendation

**Option 2: Separate send/receive locks.**

Reasons:
1. No recursive mutex (cleaner design)
2. No deadlock with the common receive→callback→send pattern
3. Clear lock hierarchy (recv → send, never reversed)
4. Minimal API change (callbacks can still send directly)
5. Separate concerns (send path and recv path are independent)

The send lock protects:
- `send_to_face()` — reads `b->face_conn`, `b->surface_id`
- `send_admin_cmd()` — reads `b->conn`
- All `masque_bind_send_*()` wrappers
- All `masque_bind_cmd_*()` wrappers

The recv lock protects:
- `recv_one()` — reads from IPC, modifies `b->state`
- `dispatch_signal()` — iterates `b->signals[]`
- `dispatch_var()` — iterates `b->vars[]`
- `auto_connect_face()` — modifies `b->face_conn`, `b->state`, `b->surface_id`
- `masque_bind_poll()` — calls `recv_one()`
- `masque_bind_drain()` — calls `recv_one()`

Callback registration (`on_signal`, `on_var`, etc.) shares the recv lock
because it modifies `b->signals[]` and `b->vars[]`.

Lifecycle functions (`connect`, `disconnect`, `hello`, `register`) use
the recv lock because they modify `b->state` and `b->conn`.

## Implementation Plan

### 1. Add locks to struct

```c
// bind_internal.h
struct masque_bind {
    pthread_mutex_t send_lock;
    pthread_mutex_t recv_lock;

    ipc_client_t *conn;
    ipc_client_t *face_conn;
    // ... rest unchanged ...
};
```

### 2. Initialise in connect()

```c
// bind.c — masque_bind_connect()
masque_bind_t *masque_bind_connect(const char *masqued_uri) {
    // ... existing code ...

    pthread_mutex_init(&b->send_lock, NULL);
    pthread_mutex_init(&b->recv_lock, NULL);

    return b;
}
```

### 3. Destroy in disconnect()

```c
// bind.c — masque_bind_disconnect()
void masque_bind_disconnect(masque_bind_t *b) {
    if (!b) return;
    // ... existing cleanup ...
    pthread_mutex_destroy(&b->send_lock);
    pthread_mutex_destroy(&b->recv_lock);
    free(b);
}
```

### 4. Wrap send operations

```c
// bind.c — send_to_face() (internal, called by send wrappers)
// No lock here — callers acquire send_lock

// bind.c — masque_bind_send_var()
int masque_bind_send_var(masque_bind_t *b, const char *name,
                         uint8_t type, const void *val) {
    if (!b) return MASQUE_BIND_ERR_CONN;
    pthread_mutex_lock(&b->send_lock);
    int rc = send_to_face(b, MSG_FACE_VAR, name, type, val);
    pthread_mutex_unlock(&b->send_lock);
    return rc;
}

// Same pattern for all masque_bind_send_*() and masque_bind_cmd_*()
```

### 5. Wrap receive operations

```c
// bind.c — masque_bind_poll()
int masque_bind_poll(masque_bind_t *b, int timeout_ms) {
    if (!b || !b->conn) return MASQUE_BIND_ERR_CONN;

    // poll() doesn't need lock — it just waits for fd readiness
    struct pollfd fds[2];
    // ... setup fds ...

    int n = poll(fds, nfds, timeout_ms);
    if (n <= 0) return n;

    // Lock for dispatch
    pthread_mutex_lock(&b->recv_lock);
    int result = 0;
    if (fds[0].revents & POLLIN) {
        int rc = recv_one(b, b->conn);
        if (rc < 0) result = rc;
    }
    if (nfds > 1 && (fds[1].revents & POLLIN)) {
        int rc = recv_one(b, b->face_conn);
        if (rc < 0) result = rc;
    }
    pthread_mutex_unlock(&b->recv_lock);

    return result;
}
```

### 6. Wrap callback registration

```c
// bind.c — masque_bind_on_signal()
int masque_bind_on_signal(masque_bind_t *b, const char *name,
                          masque_signal_fn fn, void *ud) {
    if (!b || !name || !fn) return MASQUE_BIND_ERR_CONN;

    pthread_mutex_lock(&b->recv_lock);
    if (b->signal_count >= BIND_MAX_SIGNALS) {
        pthread_mutex_unlock(&b->recv_lock);
        return MASQUE_BIND_ERR_NOMEM;
    }
    bind_signal_entry_t *e = &b->signals[b->signal_count++];
    strncpy(e->name, name, sizeof(e->name) - 1);
    e->name[sizeof(e->name) - 1] = '\0';
    e->fn = fn;
    e->ud = ud;
    pthread_mutex_unlock(&b->recv_lock);
    return 0;
}

// Same pattern for on_var(), on_var_all(), on_face_crashed(), etc.
```

### 7. Wrap lifecycle functions

```c
// bind.c — masque_bind_hello()
int masque_bind_hello(masque_bind_t *b, const char *app_name, int is_admin) {
    if (!b || !b->conn || !app_name) return MASQUE_BIND_ERR_CONN;

    // Build message (no lock needed — local variables)
    // ...

    // Send (needs send_lock for b->conn)
    pthread_mutex_lock(&b->send_lock);
    int rc = ipc_client_send(b->conn, msg, msg_len);
    pthread_mutex_unlock(&b->send_lock);

    // Update state (needs recv_lock)
    if (rc == 0) {
        pthread_mutex_lock(&b->recv_lock);
        b->state = BIND_WAITING_FACE;
        pthread_mutex_unlock(&b->recv_lock);
    }

    return rc == 0 ? 0 : MASQUE_BIND_ERR_SEND;
}
```

### 8. Update dispatch functions

```c
// bind.c — dispatch_signal()
// Called with recv_lock held — no additional locking needed

static void dispatch_signal(masque_bind_t *b, const uint8_t *payload,
                            uint16_t payload_len) {
    // ... parse name and value ...

    for (int i = 0; i < b->signal_count; i++) {
        if (strcmp(b->signals[i].name, name) == 0) {
            // Callback may call send_var() — acquires send_lock
            // This is safe because send_lock is not held
            b->signals[i].fn(b, name, type, val, val_len,
                             b->signals[i].ud);
            return;
        }
    }
}
```

## Lock Order

```
recv_lock → send_lock (never reversed)
```

This order is enforced by:
- `masque_bind_poll()` acquires recv_lock, then callbacks acquire send_lock
- Lifecycle functions acquire recv_lock for state, send_lock for IPC
- Never hold both locks simultaneously from the same path

## Testing

### Stress Test

```c
// test_threaded.c
#include "bind.h"
#include <pthread.h>

#define NUM_THREADS 4
#define NUM_SENDS 10000

static masque_bind_t *b;
static volatile int send_count = 0;

void *sender_thread(void *arg) {
    for (int i = 0; i < NUM_SENDS; i++) {
        masque_bind_send_var_int(b, "count", i);
        __sync_fetch_and_add(&send_count, 1);
    }
    return NULL;
}

int main(void) {
    b = masque_bind_connect("unix:///tmp/test.sock");
    // ... setup ...

    pthread_t threads[NUM_THREADS];
    for (int i = 0; i < NUM_THREADS; i++)
        pthread_create(&threads[i], NULL, sender_thread, NULL);

    // Event loop
    while (send_count < NUM_THREADS * NUM_SENDS) {
        masque_bind_poll(b, 100);
    }

    for (int i = 0; i < NUM_THREADS; i++)
        pthread_join(threads[i], NULL);

    masque_bind_disconnect(b);
    return 0;
}
```

### Valgrind/Helgrind

```bash
valgrind --tool=helgrind ./test_threaded
```

Checks for:
- Data races on shared memory
- Deadlocks
- Lock ordering violations

## Future Work

### libmasque-face Thread Safety

Facades are currently single-threaded (event-driven, no callbacks from
multiple threads). If facades need to handle multiple app connections
concurrently, similar locking would be needed.

Priority: Low. Facades don't benefit from multi-threading because
rendering is inherently sequential (one frame at a time).

### Thread-Safe IPC Layer

The IPC layer has a minor race in `nng_init()`:

```c
static int nng_inited = 0;
if (!nng_inited) {
    nng_init(NULL);
    nng_inited = 1;
}
```

Two threads could both read `nng_inited == 0` and call `nng_init()`.
NNG's `nng_init()` is idempotent, so this is benign. But it's technically
a data race. Fix with `pthread_once` or `__atomic_store_n`.

Priority: Negligible. NNG handles this internally.

## Summary

| Approach | Complexity | Deadlock-safe | API change | Recommendation |
|----------|-----------|---------------|------------|----------------|
| Recursive mutex | Low | Yes | None | Acceptable |
| Separate locks | Medium | Yes | None | **Recommended** |
| Send queue | High | Yes | Major | Not recommended |
| Lock-free | Very high | Yes | Major | Not recommended |

**Decision needed:** Option 1 (recursive mutex) or Option 2 (separate locks).

Option 1 is simpler to implement but has the "code smell" of recursive mutexes.
Option 2 is cleaner but requires more careful implementation.

Both are correct. The choice is between simplicity and cleanliness.
