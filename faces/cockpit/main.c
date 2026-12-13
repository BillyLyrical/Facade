/* main.c */
/* cockpit — 3D rack-mount face for Facade (C99 + Raylib) */

#define _DEFAULT_SOURCE

#include "cockpit.h"
#include "widget.h"
#include "raymath.h"
#include "../../facade/src/log.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>

typedef enum {
	COCKPIT_NORMAL,
	COCKPIT_CLOSING,
	COCKPIT_DEAD
} cockpit_state_t;

static facade_face_conn_t *face = NULL;
static CockpitTree tree;
static cockpit_state_t state = COCKPIT_NORMAL;
static volatile int g_running = 1;
static volatile int g_capture_pending = 0;
static volatile uint16_t g_capture_surface = 0;
static uint16_t g_session_id = 0;
static uint16_t g_surface_id = 0;
/* Fixed view: screen projection is cached; set when tree/size may have changed */
static volatile int g_need_project = 1;

static void sighandler(int sig) { (void)sig; g_running = 0; }

/* --- Face callbacks --- */

static void on_widget(uint16_t session_id, uint16_t sid, int32_t wtype, uint32_t nid,
                      uint8_t child_count, const uint32_t *child_ids, void *ud) {
	(void)sid; (void)ud;
	CockpitWidget *w = cockpit_add(&tree, nid, wtype);
	if (!w) return;
	if (tree.count == 1) tree.root_id = nid;
	if (child_ids && child_count > 0) {
		int n = child_count < COCKPIT_MAX_CHILDREN ? (int)child_count : COCKPIT_MAX_CHILDREN;
		memcpy(w->children, child_ids, (size_t)n * sizeof(uint32_t));
		w->child_count = n;
	}
	log_debug("cockpit: widget type=%d id=%u children=%d", wtype, nid, w->child_count);
}

static void on_prop(uint16_t session_id, uint16_t sid, uint32_t nid, int32_t pkey,
                    uint8_t type, const void *val, uint16_t len, void *ud) {
	(void)sid; (void)ud;
	CockpitWidget *w = cockpit_find(&tree, nid);
	if (!w) return;

	switch (type) {
	case TAG_STRING:
		cockpit_set_str(w, pkey, val ? (const char *)val : "");
		break;
	case TAG_INT:
		if (val && len >= sizeof(int64_t))
			cockpit_set_int(w, pkey, *(const int64_t *)val);
		else if (val && len >= sizeof(int32_t))
			cockpit_set_int(w, pkey, (int64_t)*(const int32_t *)val);
		break;
	case TAG_FLOAT:
		if (val && len >= sizeof(double))
			cockpit_set_int(w, pkey, (int64_t)*(const double *)val);
		break;
	case TAG_BOOL:
		if (val && len >= 1)
			cockpit_set_bool(w, pkey, *(const uint8_t *)val);
		break;
	default:
		break;
	}
	/* text/width changes affect content-sized layout + labels */
	g_need_project = 1;
}

static void on_bind(uint16_t session_id, uint16_t sid, uint32_t nid, int32_t pkey,
                    uint8_t btype, const char *var, void *ud) {
	(void)sid; (void)nid; (void)pkey; (void)btype; (void)var; (void)ud;
}

static void on_done(uint16_t session_id, uint16_t sid, void *ud) {
	(void)ud;
	g_session_id = session_id;
	g_surface_id = sid;
	g_need_project = 1;
	log_info("cockpit: surface %u tree complete", sid);
}

static void on_var(uint16_t session_id, uint16_t sid, uint32_t nid, int32_t pkey,
                   uint8_t type, const void *val, uint16_t len, void *ud) {
	on_prop(session_id, sid, nid, pkey, type, val, len, ud);
}

static void on_signal(uint16_t session_id, uint16_t sid, const char *name, uint8_t type,
                      const void *val, uint16_t len, void *ud) {
	(void)sid; (void)type; (void)val; (void)len; (void)ud;
	log_info("cockpit: signal '%s'", name ? name : "");
}

static void on_log(int level, const char *msg, void *ud) {
	(void)ud;
	log_info("[facaded lvl=%d] %s", level, msg ? msg : "");
}

static void on_config(uint16_t session_id, uint16_t sid, uint8_t dialect, const char *content,
                      uint32_t len, void *ud) {
	(void)sid; (void)ud;
	cockpit_stylesheet_apply(dialect, content, len);
}

static void on_close(uint16_t session_id, uint16_t sid, void *ud) {
	(void)ud;
	log_info("cockpit: surface %u closed", sid);
	/* Broker-initiated drop: clear tree, prepare for potential rebuild */
	cockpit_tree_init(&tree);
	g_surface_id = 0;
	if (state == COCKPIT_NORMAL)
		state = COCKPIT_CLOSING;
}

static void on_hide(uint16_t session_id, uint16_t sid, uint8_t reason, void *ud) {
	(void)sid; (void)ud;
	log_info("cockpit: hide surface reason=%u", reason);
	if (IsWindowReady()) MinimizeWindow();
}

static void on_close_ack(uint16_t session_id, uint16_t sid, void *ud) {
	(void)sid; (void)ud;
	log_info("cockpit: close ack");
	state = COCKPIT_DEAD;
	g_running = 0;
}

static void on_capture(uint16_t session_id, uint16_t sid, void *ud) {
	(void)ud;
	g_capture_surface = sid;
	g_capture_pending = 1;
}

/* --- Entry --- */

int main(int argc, char **argv) {
	const char *uri = NULL;
	uint32_t session_id = 0;

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--facaded-socket") == 0 && i + 1 < argc)
			uri = argv[++i];
		else if (strcmp(argv[i], "--session-id") == 0 && i + 1 < argc)
			session_id = (uint32_t)atoi(argv[++i]);
		else if (!uri)
			uri = argv[i];
		else if (!session_id)
			session_id = (uint32_t)atoi(argv[++i]);
	}

	if (!uri || !session_id) {
		fprintf(stderr, "usage: cockpit --facaded-socket <uri> --session-id <id>\n");
		return 1;
	}

	char log_path[128];
	snprintf(log_path, sizeof(log_path), "/home/clam/dev/tmp/cockpit-%u.log", session_id);
	log_init(log_path);
	log_set_session(session_id);
	log_info("cockpit starting: uri=%s session=%u", uri, session_id);

	signal(SIGINT, sighandler);
	signal(SIGTERM, sighandler);

	cockpit_tree_init(&tree);

	face = facade_face_connect(uri, session_id);
	if (!face) {
		log_error("cockpit: failed to connect to %s", uri);
		log_close();
		return 1;
	}

	facade_face_on_widget(face, on_widget, NULL);
	facade_face_on_prop(face, on_prop, NULL);
	facade_face_on_bind(face, on_bind, NULL);
	facade_face_on_done(face, on_done, NULL);
	facade_face_on_var(face, on_var, NULL);
	facade_face_on_signal(face, on_signal, NULL);
	facade_face_set_log(face, on_log, NULL);
	facade_face_on_config(face, on_config, NULL);
	facade_face_on_close(face, on_close, NULL);
	facade_face_on_close_ack(face, on_close_ack, NULL);
	facade_face_on_hide(face, on_hide, NULL);
	facade_face_on_capture(face, on_capture, NULL);

	char listen_uri[128];
	snprintf(listen_uri, sizeof(listen_uri), "unix:///tmp/cockpit-%u.sock", session_id);
	facade_face_hello(face, listen_uri);

	int got_tree = facade_face_wait_for_tree(face, 2000);
	if (got_tree <= 0) {
		log_error("cockpit: timed out waiting for widget tree");
		facade_face_disconnect(face);
		log_close();
		return 1;
	}

	CockpitWidget *win = NULL;
	for (int i = 0; i < tree.count; i++) {
		if (tree.widgets[i].type == WIDGET_WINDOW) {
			win = &tree.widgets[i];
			break;
		}
	}

	int win_w = win ? (int)cockpit_get_int(win, PROP_WIDTH, 1120) : 1120;
	int win_h = win ? (int)cockpit_get_int(win, PROP_HEIGHT, 768) : 768;
	const char *title = win ? cockpit_get_str(win, PROP_TITLE, "Cockpit") : "Cockpit";

	SetConfigFlags(FLAG_VSYNC_HINT | FLAG_WINDOW_RESIZABLE | FLAG_MSAA_4X_HINT);
	InitWindow(win_w, win_h, title);
	SetTargetFPS(60);

	/* Fixed camera looking straight at the stationary, slightly angled rack panel */
	Camera3D cam = { 0 };
	cam.position = (Vector3){ 0.0f, 0.0f, 650.0f };
	cam.target = (Vector3){ 0.0f, 0.0f, 0.0f };
	cam.up = (Vector3){ 0.0f, 1.0f, 0.0f };
	cam.fovy = 42.0f;
	cam.projection = CAMERA_PERSPECTIVE;

	const float pitch_deg = 3.5f;
	const float yaw_deg = -6.5f;
	Matrix mat_rot = MatrixMultiply(
		MatrixRotateX(pitch_deg * DEG2RAD),
		MatrixRotateY(yaw_deg * DEG2RAD)
	);
	Matrix mat_inv = MatrixInvert(mat_rot);

	const float panel_w = 500.0f;
	const float panel_h = 360.0f;
	const float panel_thick = 18.0f;

	cockpit_layout(&tree, panel_w, panel_h);
	cockpit_project(&tree, cam, mat_rot);
	facade_face_ready(face, g_session_id, g_surface_id);
	log_info("cockpit: FACE_READY sent for surface %u", g_surface_id);

	CockpitCtx ctx = { .face = face, .session_id = g_session_id, .surface_id = g_surface_id, .tree = &tree };
	int last_sw = 0, last_sh = 0;

	while (g_running) {
		/* User closed the window: hide-first, wait for CLOSE_ACK (V4).
		 * WindowShouldClose stays true once X is hit — leave the loop
		 * only after we've sent CMD_CLOSE (or broker already did). */
		if (WindowShouldClose() && state == COCKPIT_NORMAL && g_surface_id) {
			log_info("cockpit: window close — hide-first, CMD_CLOSE sid=%u", g_surface_id);
			MinimizeWindow();
			facade_face_close(face, g_session_id, g_surface_id);
			state = COCKPIT_CLOSING;
		}
		if (state == COCKPIT_DEAD)
			break;

		int rc = facade_face_drain(face);
		/* Peer gone (squiz/facaded died): do not linger with a dead socket */
		if (rc < 0) {
			log_warn("cockpit: face drain error %d, exiting", rc);
			state = COCKPIT_DEAD;
			break;
		}

		int sw = GetScreenWidth();
		int sh = GetScreenHeight();
		if (sw != last_sw || sh != last_sh) {
			last_sw = sw;
			last_sh = sh;
			g_need_project = 1;
		}
		/* Fixed view: layout + screen projection only when tree or size changes */
		if (g_need_project) {
			cockpit_layout(&tree, panel_w, panel_h);
			cockpit_project(&tree, cam, mat_rot);
			g_need_project = 0;
		}

		if (state == COCKPIT_CLOSING) {
			static int wait_count = 0;
			if (++wait_count > 500) {
				log_warn("cockpit: close ACK timeout, forcing exit");
				state = COCKPIT_DEAD;
				break;
			}
		}

		Vector2 mouse = GetMousePosition();

		/* Mouse X sweeps light azimuth; mouse Y subtly shifts elevation */
		float nx = (sw > 0) ? ((mouse.x / (float)sw) * 2.0f - 1.0f) : 0.0f;
		float ny = (sh > 0) ? (1.0f - (mouse.y / (float)sh) * 2.0f) : 0.0f;
		float az_rad = nx * (135.0f * DEG2RAD);
		float el_rad = (26.0f + ny * 20.0f) * DEG2RAD;

		Vector3 light_dir = Vector3Normalize((Vector3){
			sinf(az_rad) * cosf(el_rad),
			sinf(el_rad),
			cosf(az_rad) * cosf(el_rad)
		});

		if (state == COCKPIT_NORMAL) {
			ctx.surface_id = g_surface_id;
			cockpit_update_input(&tree, &ctx, cam, mat_inv, panel_w, panel_h);
		}

		BeginDrawing();
		ClearBackground(cockpit_theme.bg);

		BeginMode3D(cam);
			/* Light marker above rack showing current azimuth/elevation */
			Vector3 marker = Vector3Scale(light_dir, 240.0f);
			marker.y += 195.0f;
			DrawSphere(marker, 4.5f, cockpit_theme.accent);
			DrawLine3D(marker, Vector3Add(marker, Vector3Scale(light_dir, 34.0f)), RAYWHITE);

			cockpit_draw(&tree, cam, mat_rot, light_dir, panel_w, panel_h, panel_thick);
		EndMode3D();

		/* Labels after EndMode3D — precomputed sx/sy, no per-frame project */
		cockpit_draw_labels(&tree);

		DrawText("FACADE // COCKPIT 3D FACE", 18, 16, 18, cockpit_theme.text);
		DrawText(TextFormat("Light Azimuth: %.1f deg", az_rad * RAD2DEG),
		         18, 40, 14, cockpit_theme.text_dim);

		EndDrawing();

		if (g_capture_pending) {
			g_capture_pending = 0;
			uint16_t csid = g_capture_surface;
			Image img = LoadImageFromScreen();
			int png_len = 0;
			unsigned char *png = ExportImageToMemory(img, ".png", &png_len);
			UnloadImage(img);
			if (png && png_len > 0) {
				facade_face_send_capture_image(face, g_session_id, csid, png, (uint32_t)png_len);
				MemFree(png);
			} else {
				facade_face_send_capture_image(face, g_session_id, csid, NULL, 0);
			}
		}
	}

	/* App owns session lifecycle — send exit before disconnect */
	if (g_surface_id)
		facade_face_send_signal_string(face, g_session_id, g_surface_id, "exit", NULL);
	if (state == COCKPIT_NORMAL && g_surface_id) {
		facade_face_close(face, g_session_id, g_surface_id);
		state = COCKPIT_CLOSING;
	}
	for (int i = 0; i < 100 && state != COCKPIT_DEAD; i++) {
		facade_face_drain(face);
		usleep(10000);
	}

	if (IsWindowReady()) CloseWindow();
	facade_face_disconnect(face);
	log_info("cockpit exiting");
	log_close();
	return 0;
}
