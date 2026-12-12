#ifndef FACADE_BROKER_H
#define FACADE_BROKER_H

/*
 * broker.h — public API of libfacade-broker (spec year 2025)
 *
 * The broker is a ROLE in the Facade spec: one process per user per host
 * per socket that mediates BIND apps and FACE renderers. libfacade-broker
 * is the mechanism every broker shares — sessions, surfaces, the surface
 * state machine, blueprint parse/emit, protocol dispatch. Policy (store,
 * blueprint resolution, spawning, admin allowlist, config) stays in the
 * host: facaded, squiz, or a third-party broker.
 *
 * Full ABI contract: facade/doc/abi.md. The rules that bind THIS header:
 *
 *  - Opaque handle. All state lives behind facade_broker_t; no globals.
 *  - Single-threaded pump. The library spawns no threads and is not
 *    thread-safe. You own the poll loop: call facade_broker_poll() from
 *    one thread, always.
 *  - Not re-entrant. Do not call any facade_broker_* function from inside
 *    an ops callback. Hooks fire synchronously during facade_broker_poll().
 *  - Callback signatures and this struct layout are frozen for spec year
 *    2025. Growth happens by bumping the spec year (SONAME), never by
 *    editing existing members. cb_size lets a new library detect an old
 *    caller at create time.
 *  - Pointer lifetimes: config strings (uris) are copied by
 *    facade_broker_create(). Pointers handed to ops callbacks are owned
 *    by the broker and valid only for the duration of the call, unless
 *    documented otherwise. out_text from resolve_blueprint is malloc'd
 *    and ownership passes to the broker (it frees after parsing).
 */

#include <stdint.h>
#include <stddef.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef FACADE_API
#define FACADE_API __attribute__((visibility("default")))
#endif

/* Spec year this library speaks. See facade/doc/abi.md §1. */
#define FACADE_BROKER_SPEC_YEAR 2025

typedef struct facade_broker facade_broker_t;

/*
 * Policy hooks. Every hook is optional (NULL = mechanism falls back to
 * its default or fails the operation cleanly — never crashes).
 *
 * cb_size lives on facade_broker_config_t, not here: the hooks and the
 * config grow together as one frozen-per-year block.
 */
typedef struct {
	/*
	 * REGISTER carried a blueprint *name*, not inline text.
	 * Return 0 and set *out_text to a malloc'd NUL-terminated blueprint;
	 * the broker parses it and frees it. Return -1 if unknown — the
	 * broker rejects the REGISTER. (Host decides DB vs filesystem.)
	 */
	int (*resolve_blueprint)(void *ud, const char *bp_name, char **out_text);

	/*
	 * The surface state machine needs a running face process for
	 * face_type. Return the pid, or -1 to fail (surface errors out;
	 * no respawn loop). argv is NULL-terminated, built by the mechanism
	 * (--facaded-socket, --session-id, ...); path is the binary to run.
	 * The host owns environment (LD_LIBRARY_PATH etc.).
	 */
	pid_t (*spawn_face)(void *ud, const char *face_path,
	                    char *const argv[]);

	/*
	 * face_type has no host-supplied path. Return a borrowed path valid
	 * only for the duration of this call, or NULL (mechanism then fails
	 * the spawn with a clear log). Default face policy lives here.
	 */
	const char *(*resolve_face)(void *ud, const char *face_type);

	/*
	 * A BIND HELLO arrived with is_admin=1. Return 1 to accept the
	 * admin session, 0 to reject. The mechanism enforces the decision;
	 * the host owns the allowlist (config, not DB — see plan.md).
	 */
	int (*admin_allowed)(void *ud, const char *app_name);

	void *ud;   /* passed to every hook above */
} facade_broker_ops_t;

typedef struct {
	/*
	 * Set to sizeof(facade_broker_config_t) before create. A library
	 * built for a later spec year with a larger struct accepts older
	 * callers (it reads only cb_size bytes); a newer caller against an
	 * older library is refused.
	 */
	size_t cb_size;

	/* Listeners the mechanism opens (spec-defined sockets) */
	const char *bind_uri;          /* e.g. unix://$FACADE_HOME/sock/facaded.sock */
	const char *face_uri;          /* e.g. unix://$FACADE_HOME/sock/face.sock */

	/* Policy hooks (all optional; see above) */
	facade_broker_ops_t ops;

	/* Grace timings the state machine enforces (policy values) */
	uint32_t close_grace_ms;       /* SURFACE_CLOSING grace  */
	uint32_t prompt_grace_ms;      /* REOPEN prompt grace    */
	uint32_t face_kill_ms;         /* non-blocking face kill */
} facade_broker_config_t;

/*
 * Lifecycle. Mirrors facaded_create/start/poll/stop/free — the pump
 * shape every Facade library shares (cf. facade_bind_fd/facade_face_fd).
 *
 * create: copies config strings; fails (NULL) on bad/missing cb_size or
 *         missing required uris. Does not open sockets.
 * start:  opens the BIND and FACE listeners. Fails if URIs are in use.
 * poll:   one pump: wait up to timeout_ms (-1 = forever) on the listeners
 *         and all client fds, drain ready connections, run the state
 *         machines, fire ops hooks. Call in a loop.
 * stop:   close listeners, tear down sessions (faces SIGTERMed — the
 *         teardown funnel, reason codes and all), no sockets left bound.
 * free:   release memory. Only valid after stop().
 */
FACADE_API facade_broker_t *facade_broker_create(const facade_broker_config_t *cfg);
FACADE_API int  facade_broker_start(facade_broker_t *b);
FACADE_API int  facade_broker_poll(facade_broker_t *b, int timeout_ms);
FACADE_API void facade_broker_stop(facade_broker_t *b);
FACADE_API void facade_broker_free(facade_broker_t *b);

/*
 * Listener fds, for hosts that integrate the pump into their own
 * event loop instead of calling facade_broker_poll(). Valid between
 * start() and stop().
 */
FACADE_API int facade_broker_bind_fd(const facade_broker_t *b);
FACADE_API int facade_broker_face_fd(const facade_broker_t *b);

/* Spec year this binary was built against (FACADE_BROKER_SPEC_YEAR). */
FACADE_API unsigned facade_broker_spec_year(void);

#ifdef __cplusplus
}
#endif

#endif /* FACADE_BROKER_H */
