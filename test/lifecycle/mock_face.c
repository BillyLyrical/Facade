/* mock_face.c — non-GTK face for lifecycle integration tests (Scenarios 1–4).
 *
 * Speaks the real libfacade-face API. Behaviour via env:
 *   MOCK_PROMPT=ok|force     answer for Reopen Prompt (default ok)
 *   MOCK_USER_CLOSE_MS=N     if >0, send facade_face_close after tree ready
 *   MOCK_PID=path            write getpid() for crash tests
 *   MOCK_PEER_ECHO=1         after FACE_READY, send greet signal + ack var
 *                            (N2 peer round-trip; default off)
 *
 * Tricky: facaded posix_spawns this process, so it inherits facaded's
 * environ — not the test's setenv(). Per-scenario knobs go in MOCK_ENV
 * (default tmp/mock.env), KEY=VAL lines, loaded at startup.
 */

#define _GNU_SOURCE
#define FACADE_LOG_FILE
#include "../../facade/src/face/face.h"
#include "../../facade/src/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <poll.h>
#include <sys/time.h>

static facade_face_conn_t *g_face;
static volatile int g_running = 1;
static uint16_t g_sid;
static uint16_t g_surf;
static int g_hidden;
static int g_prompt_seen;
static int g_hide_seen;
static int g_echo_pending;
static int g_widgets_ready;
static long g_ready_at_ms;

static long now_ms(void) {
	struct timeval tv;
	gettimeofday(&tv, NULL);
	return (long)tv.tv_sec * 1000L + tv.tv_usec / 1000L;
}

static void sighandler(int sig) {
	(void)sig;
	g_running = 0;
}

/* Load KEY=VAL lines into the environment. Empty lines and # comments skip. */
static void load_mock_env(void) {
	const char *path = getenv("MOCK_ENV");
	if (!path || !path[0]) path = "tmp/mock.env";
	FILE *f = fopen(path, "r");
	if (!f) return;
	char line[256];
	while (fgets(line, sizeof(line), f)) {
		char *nl = strchr(line, '\n');
		if (nl) *nl = 0;
		if (!line[0] || line[0] == '#') continue;
		char *eq = strchr(line, '=');
		if (!eq || eq == line) continue;
		*eq = 0;
		setenv(line, eq + 1, 1);
	}
	fclose(f);
}

/* FACE_REUSE keeps this process alive across scenarios. Refresh both the
 * env file and the pid file so each scenario sees its own knobs and can
 * find our pid even when we were not respawned. */
static void write_pid(void) {
	const char *pid_path = getenv("MOCK_PID");
	if (!pid_path) return;
	FILE *pf = fopen(pid_path, "w");
	if (pf) { fprintf(pf, "%d\n", (int)getpid()); fclose(pf); }
}

static void on_done(uint16_t sid, uint16_t surf, void *ud) {
	(void)ud;
	load_mock_env();
	write_pid();
	g_sid = sid;
	g_surf = surf;
	/* TEMPORARY Bug-5: simulate veneer's async widget build. Vars that
	 * arrive before widgets exist are dropped (H1). FACE_READY is still
	 * sent immediately — same as attach-live replace.c faking it. */
	{
		const char *rm = getenv("MOCK_REBUILD_MS");
		int rebuild_ms = rm ? atoi(rm) : 0;
		if (rebuild_ms > 0) {
			g_widgets_ready = 0;
			g_ready_at_ms = now_ms() + rebuild_ms;
			facade_face_surface_mark_unbuilt(g_face, sid, surf);
			log_info("mock_face: DONE sid=%u surf=%u — rebuild_queue %d ms (FACE_READY now)",
			         sid, surf, rebuild_ms);
		} else {
			g_widgets_ready = 1;
			log_info("mock_face: DONE sid=%u surf=%u — FACE_READY", sid, surf);
		}
	}
	facade_face_ready(g_face, sid, surf);

	/* N2 peer round-trip: after ready, push a signal (and optional var)
	 * back toward the remote app. MUST wait until the poll loop has
	 * drained at least once — peer_proxy connects at FACE_HELLO but the
	 * face's app_srv only accepts it in drain_data; send_to_apps is a
	 * no-op while app_count==0. Deferred via g_echo_pending. Default
	 * off so lifecycle stays put. */
	const char *echo = getenv("MOCK_PEER_ECHO");
	if (echo && echo[0] == '1') {
		g_sid = sid;
		g_surf = surf;
		g_echo_pending = 1;
		log_info("mock_face: PEER_ECHO queued signal='greet' + var='ack'");
	}

	const char *ms = getenv("MOCK_USER_CLOSE_MS");
	if (ms && atoi(ms) > 0) {
		int delay = atoi(ms);
		log_info("mock_face: auto user-close in %d ms", delay);
		usleep((useconds_t)delay * 1000);
		if (g_running) {
			log_info("mock_face: USER_CLOSE (hide-first + CMD_CLOSE)");
			g_hidden = 1;
			facade_face_close(g_face, sid, surf);
		}
	}
}

static void on_hide(uint16_t sid, uint16_t surf, uint8_t reason, void *ud) {
	(void)ud;
	g_hide_seen++;
	g_hidden = 1;
	log_info("mock_face: HIDE sid=%u surf=%u reason=%u", sid, surf, reason);
}

static void on_close(uint16_t sid, uint16_t surf, void *ud) {
	(void)ud;
	log_info("mock_face: CLOSE/DESTROY sid=%u surf=%u", sid, surf);
	g_hidden = 1;
}

static void on_close_ack(uint16_t sid, uint16_t surf, void *ud) {
	(void)ud;
	log_info("mock_face: CLOSE_ACK sid=%u surf=%u — exit", sid, surf);
	g_running = 0;
}

static void on_prompt_reopen(uint16_t sid, uint16_t surf, uint8_t reason,
                             uint32_t remaining, const char *text, void *ud) {
	(void)ud;
	g_prompt_seen++;
	log_info("mock_face: PROMPT_REOPEN sid=%u surf=%u reason=%u remaining=%u text='%s'",
	         sid, surf, reason, remaining, text ? text : "");
	const char *mode = getenv("MOCK_PROMPT");
	int force = mode && strcmp(mode, "force") == 0;
	if (force) {
		log_info("mock_face: Force Close");
		facade_face_force_close(g_face, sid, surf);
		g_running = 0;
	} else {
		log_info("mock_face: Reopen OK (unhide, no rebuild)");
		g_hidden = 0;
		facade_face_reopen_ok(g_face, sid, surf);
	}
}

static void on_log(int level, const char *msg, void *ud) {
	(void)ud;
	const char *lv[] = { "DEBUG", "INFO", "WARN", "ERROR" };
	fprintf(stderr, "[mock_face %s] %s\n",
	        (level >= 0 && level <= 3) ? lv[level] : "?", msg);
}

/* VAR_SET from app (local or peer-proxied). Fires only when a binding
 * for the var name exists — bindings come from the delivered tree. */
static void on_var(uint16_t sid, uint16_t surf, uint32_t node, int32_t prop,
                   uint8_t type, const void *val, uint16_t val_len, void *ud) {
	(void)ud;
	char buf[64];
	snprintf(buf, sizeof(buf), "%.*s", (int)val_len, val ? (const char *)val : "");
	if (!g_widgets_ready) {
		log_info("mock_face: VAR_DROP_NO_WIDGET s%u/%u node=%u prop=%d val='%s'",
		         sid, surf, node, prop, buf);
		return;
	}
	log_info("mock_face: VAR s%u/%u node=%u prop=%d type=%u val='%s'",
	         sid, surf, node, prop, type, buf);
}

/* SIGNAL_SEND from app — no binding required. */
static void on_signal(uint16_t sid, uint16_t surf, const char *name,
                      uint8_t type, const void *val, uint16_t val_len, void *ud) {
	(void)ud;
	char buf[64];
	snprintf(buf, sizeof(buf), "%.*s", (int)val_len, val ? (const char *)val : "");
	log_info("mock_face: SIGNAL s%u/%u name='%s' type=%u val='%s'",
	         sid, surf, name ? name : "?", type, buf);
}

int main(int argc, char **argv) {
	load_mock_env();

	const char *uri = NULL;
	uint32_t session_id = 0;
	const char *log_path = getenv("MOCK_LOG");
	if (!log_path) log_path = "log/mock_face.log";
	log_init(log_path);
	log_info("mock_face: env loaded (MOCK_USER_CLOSE_MS=%s MOCK_PROMPT=%s MOCK_PID=%s)",
	         getenv("MOCK_USER_CLOSE_MS") ? getenv("MOCK_USER_CLOSE_MS") : "-",
	         getenv("MOCK_PROMPT") ? getenv("MOCK_PROMPT") : "-",
	         getenv("MOCK_PID") ? getenv("MOCK_PID") : "-");

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--facaded-socket") == 0 && i + 1 < argc)
			uri = argv[++i];
		else if (strcmp(argv[i], "--session-id") == 0 && i + 1 < argc)
			session_id = (uint32_t)atoi(argv[++i]);
	}
	if (!uri || !session_id) {
		fprintf(stderr, "usage: mock_face --facaded-socket URI --session-id N\n");
		return 1;
	}

	write_pid();

	signal(SIGINT, sighandler);
	signal(SIGTERM, sighandler);

	log_info("mock_face: connect %s session=%u", uri, session_id);
	g_face = facade_face_connect(uri, session_id);
	if (!g_face) {
		log_error("mock_face: connect failed");
		return 1;
	}

	facade_face_on_done(g_face, on_done, NULL);
	facade_face_on_hide(g_face, on_hide, NULL);
	facade_face_on_close(g_face, on_close, NULL);
	facade_face_on_close_ack(g_face, on_close_ack, NULL);
	facade_face_on_prompt_reopen(g_face, on_prompt_reopen, NULL);
	facade_face_on_var(g_face, on_var, NULL);
	facade_face_on_signal(g_face, on_signal, NULL);
	facade_face_set_log(g_face, on_log, NULL);

	/* pid+session: two mock_face processes (face-swap) must not collide
	 * on the same app listen path while the old seat still holds it. */
	char listen[128];
	snprintf(listen, sizeof(listen), "unix:///tmp/mock-face-%d-%u.sock",
	         (int)getpid(), session_id);
	facade_face_hello(g_face, listen);

	if (facade_face_wait_for_tree(g_face, 5000) <= 0) {
		log_error("mock_face: no tree in 5s");
		facade_face_disconnect(g_face);
		return 1;
	}

	while (g_running) {
		/* facade_face_poll watches facaded + app_srv. A raw poll on
		 * facade_face_fd alone misses peer_proxy CONNECT — send_to_apps
		 * then sees app_count==0 and the echo is lost. */
		int n = facade_face_poll(g_face, 100);
		if (n < 0 && n != FACADE_FACE_ERR_REENTRANT) {
			log_warn("mock_face: poll error %d", n);
			break;
		}
		if (!g_widgets_ready && g_ready_at_ms && now_ms() >= g_ready_at_ms) {
			g_widgets_ready = 1;
			g_ready_at_ms = 0;
			facade_face_surface_mark_built(g_face, g_sid, g_surf);
			log_info("mock_face: widgets_ready (late)");
		}
		/* Echo after the proxy is accepted as an app. nng dial is async —
		 * retry a few times rather than fire once into app_count==0. */
		if (g_echo_pending) {
			int rs = -1, rv = -1;
			for (int t = 0; t < 20 && (rs != 0 || rv != 0); t++) {
				facade_face_drain(g_face);
				rs = facade_face_send_signal_string(g_face, g_sid, g_surf, "greet", "peer-echo");
				rv = facade_face_send_var_string(g_face, g_sid, g_surf, "ack", "ready");
				if (rs != 0 || rv != 0)
					poll(NULL, 0, 20);
			}
			g_echo_pending = 0;
			log_info("mock_face: PEER_ECHO sent greet rc=%d ack rc=%d", rs, rv);
		}
	}

	log_info("mock_face: exit prompt=%d hide=%d hidden=%d",
	         g_prompt_seen, g_hide_seen, g_hidden);
	facade_face_disconnect(g_face);
	log_close();
	return 0;
}
