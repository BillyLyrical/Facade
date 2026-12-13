/* widget.c */
/* cockpit — layout, 3D rack-panel draw, pointer input */

#define _DEFAULT_SOURCE
#include "widget.h"
#include "cockpit.h"
#include "raymath.h"
#include "rlgl.h"
#include "../../facade/src/log.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

/* Interactive controls get content-sized widths; bars/labels stay full-bleed. */
static bool is_button_like(int32_t type) {
	return type == WIDGET_BUTTON || type == WIDGET_STEPPER ||
	       type == WIDGET_COMBOBOX || type == WIDGET_CHECKBOX ||
	       type == WIDGET_RADIO || type == WIDGET_LINK;
}

static bool is_bar_like(int32_t type) {
	return type == WIDGET_SLIDER || type == WIDGET_PROGRESSBAR ||
	       type == WIDGET_SEPARATOR || type == WIDGET_STATUSBAR ||
	       type == WIDGET_ENTRY || type == WIDGET_TEXTAREA;
}

static const char *widget_label(const CockpitWidget *w) {
	const char *s = cockpit_get_str(w, PROP_TEXT, NULL);
	if (!s || !*s) s = cockpit_get_str(w, PROP_TITLE, NULL);
	return s;
}

/* Display string for a widget (checkbox/stepper decorate the label). */
static void widget_display(const CockpitWidget *w, char *out, size_t out_sz) {
	const char *label = widget_label(w);
	if (!label) label = "";
	out[0] = '\0';

	if (w->type == WIDGET_STEPPER) {
		int rc = snprintf(out, out_sz, "[-] %s [%lld]",
		                  label, (long long)cockpit_get_int(w, PROP_VALUE, 0));
		if (rc < 0 || (size_t)rc >= out_sz) out[0] = '\0';
	} else if (w->type == WIDGET_CHECKBOX) {
		int rc = snprintf(out, out_sz, "[%c] %s",
		                  cockpit_get_bool(w, PROP_CHECKED, 0) ? 'X' : ' ', label);
		if (rc < 0 || (size_t)rc >= out_sz) out[0] = '\0';
	} else if (w->type == WIDGET_RADIO) {
		int rc = snprintf(out, out_sz, "(%c) %s",
		                  cockpit_get_bool(w, PROP_CHECKED, 0) ? '*' : ' ', label);
		if (rc < 0 || (size_t)rc >= out_sz) out[0] = '\0';
	} else if (w->type == WIDGET_COMBOBOX) {
		const char *opts = cockpit_get_str(w, PROP_OPTIONS, "");
		int sel = (int)cockpit_get_int(w, PROP_SELECTED, 0);
		/* pick sel-th comma-separated token (first pass: count only) */
		const char *p = opts;
		int idx = 0;
		const char *start = p;
		while (*p && idx < sel) {
			if (*p == ',') { idx++; start = p + 1; }
			p++;
		}
		while (*start == ' ') start++;
		char tok[64];
		size_t n = 0;
		while (start[n] && start[n] != ',' && n + 1 < sizeof(tok)) {
			tok[n] = start[n];
			n++;
		}
		tok[n] = '\0';
		/* trim trailing space */
		while (n > 0 && (tok[n - 1] == ' ' || tok[n - 1] == '\t')) tok[--n] = '\0';
		int rc = snprintf(out, out_sz, "%s  v", tok[0] ? tok : label);
		if (rc < 0 || (size_t)rc >= out_sz) out[0] = '\0';
	} else {
		int rc = snprintf(out, out_sz, "%s", label);
		if (rc < 0 || (size_t)rc >= out_sz) out[0] = '\0';
	}
}

/* --- Layout: vertical stack; content-sized controls, full-width bars --- */

void cockpit_layout(CockpitTree *t, float panel_w, float panel_h) {
	float margin = 28.0f;
	float x0 = -panel_w * 0.5f + margin;
	float y0 = -panel_h * 0.5f + margin;
	float avail_w = panel_w - margin * 2.0f;
	float cur_y = y0;
	int fs = (int)cockpit_theme.font_size;
	if (fs < 8) fs = 12;

	for (int i = 0; i < t->count; i++) {
		CockpitWidget *w = &t->widgets[i];
		if (w->type == WIDGET_APP || w->type == WIDGET_WINDOW || w->type == WIDGET_BOX)
			continue;
		if (w->type == WIDGET_HSPACER || w->type == WIDGET_VSPACER) {
			/* gap only — no body */
			cur_y += (float)cockpit_get_int(w, PROP_HEIGHT, 12);
			continue;
		}

		float h = 40.0f;
		float ext = 12.0f;
		bool full = true;

		if (w->type == WIDGET_LABEL || w->type == WIDGET_TITLE) {
			h = 26.0f;
			ext = 2.0f;
			full = false;
		} else if (w->type == WIDGET_STATUSBAR) {
			h = 28.0f;
			ext = 6.0f;
		} else if (w->type == WIDGET_SLIDER || w->type == WIDGET_PROGRESSBAR) {
			h = 22.0f;
			ext = 8.0f;
		} else if (w->type == WIDGET_SEPARATOR) {
			h = 3.0f;
			ext = 2.0f;
		} else if (w->type == WIDGET_ENTRY) {
			h = 34.0f;
			ext = 8.0f;
		} else if (is_button_like(w->type)) {
			h = 38.0f;
			ext = 14.0f;
			full = false;
		}

		char disp[320];
		widget_display(w, disp, sizeof(disp));
		int tw = disp[0] ? MeasureText(disp, fs) : 0;

		int64_t pw = cockpit_get_int(w, PROP_WIDTH, 0);
		float rw;
		if (pw > 0 && (float)pw <= avail_w) {
			rw = (float)pw;
		} else if (full || is_bar_like(w->type)) {
			rw = avail_w;
		} else if (tw > 0) {
			rw = (float)tw + 36.0f; /* padding both sides */
			if (rw > avail_w) rw = avail_w;
		} else {
			rw = avail_w * 0.45f;
		}

		float rx = x0 + (avail_w - rw) * 0.5f;
		w->panel_rect = (Rectangle){ rx, cur_y, rw, h };
		w->extrusion = ext;

		cur_y += h + 10.0f;
		if (cur_y > panel_h * 0.5f - margin)
			break; /* overflow: stop stacking (panel is finite) */
	}
}

/* --- Directional lighting for box faces --- */

static Color shade_box_face(Color base, Vector3 local_normal, Matrix panel_rot,
                            Vector3 light_dir, float ambient, float diffuse_gain,
                            float spec_gain) {
	Vector3 n = Vector3Normalize(Vector3Transform(local_normal, panel_rot));
	float ndotl = Vector3DotProduct(n, light_dir);
	float diff = ndotl > 0.0f ? ndotl : 0.0f;

	Vector3 view_dir = { 0.0f, 0.0f, 1.0f };
	Vector3 h = Vector3Normalize(Vector3Add(light_dir, view_dir));
	float ndoth = Vector3DotProduct(n, h);
	float spec = ndoth > 0.0f ? powf(ndoth, 28.0f) : 0.0f;

	float k = ambient + diff * diffuse_gain;
	float r = (float)base.r * k + 255.0f * spec * spec_gain;
	float g = (float)base.g * k + 255.0f * spec * spec_gain;
	float b = (float)base.b * k + 255.0f * spec * spec_gain;

	return (Color){
		(unsigned char)(r > 255.0f ? 255.0f : (r < 0.0f ? 0.0f : r)),
		(unsigned char)(g > 255.0f ? 255.0f : (g < 0.0f ? 0.0f : g)),
		(unsigned char)(b > 255.0f ? 255.0f : (b < 0.0f ? 0.0f : b)),
		base.a
	};
}

static void draw_lit_box_local(Vector3 c, Vector3 s, Matrix panel_rot,
                               Vector3 light_dir, Color base, Color edge) {
	float hx = s.x * 0.5f, hy = s.y * 0.5f, hz = s.z * 0.5f;

	Vector3 n000 = { c.x - hx, c.y - hy, c.z - hz };
	Vector3 n100 = { c.x + hx, c.y - hy, c.z - hz };
	Vector3 n110 = { c.x + hx, c.y + hy, c.z - hz };
	Vector3 n010 = { c.x - hx, c.y + hy, c.z - hz };

	Vector3 f001 = { c.x - hx, c.y - hy, c.z + hz };
	Vector3 f101 = { c.x + hx, c.y - hy, c.z + hz };
	Vector3 f111 = { c.x + hx, c.y + hy, c.z + hz };
	Vector3 f011 = { c.x - hx, c.y + hy, c.z + hz };

	Color cf = shade_box_face(base, (Vector3){  0,  0,  1 }, panel_rot, light_dir, 0.42f, 0.70f, 0.18f);
	Color cb = shade_box_face(base, (Vector3){  0,  0, -1 }, panel_rot, light_dir, 0.30f, 0.45f, 0.04f);
	Color cr = shade_box_face(base, (Vector3){  1,  0,  0 }, panel_rot, light_dir, 0.34f, 0.72f, 0.22f);
	Color cl = shade_box_face(base, (Vector3){ -1,  0,  0 }, panel_rot, light_dir, 0.34f, 0.72f, 0.22f);
	Color ct = shade_box_face(base, (Vector3){  0,  1,  0 }, panel_rot, light_dir, 0.36f, 0.74f, 0.22f);
	Color cd = shade_box_face(base, (Vector3){  0, -1,  0 }, panel_rot, light_dir, 0.30f, 0.62f, 0.10f);

	rlBegin(RL_TRIANGLES);
		rlColor4ub(cf.r, cf.g, cf.b, cf.a);
		rlVertex3f(f001.x, f001.y, f001.z); rlVertex3f(f101.x, f101.y, f101.z); rlVertex3f(f111.x, f111.y, f111.z);
		rlVertex3f(f001.x, f001.y, f001.z); rlVertex3f(f111.x, f111.y, f111.z); rlVertex3f(f011.x, f011.y, f011.z);
		rlColor4ub(cb.r, cb.g, cb.b, cb.a);
		rlVertex3f(n100.x, n100.y, n100.z); rlVertex3f(n000.x, n000.y, n000.z); rlVertex3f(n010.x, n010.y, n010.z);
		rlVertex3f(n100.x, n100.y, n100.z); rlVertex3f(n010.x, n010.y, n010.z); rlVertex3f(n110.x, n110.y, n110.z);
		rlColor4ub(cr.r, cr.g, cr.b, cr.a);
		rlVertex3f(f101.x, f101.y, f101.z); rlVertex3f(n100.x, n100.y, n100.z); rlVertex3f(n110.x, n110.y, n110.z);
		rlVertex3f(f101.x, f101.y, f101.z); rlVertex3f(n110.x, n110.y, n110.z); rlVertex3f(f111.x, f111.y, f111.z);
		rlColor4ub(cl.r, cl.g, cl.b, cl.a);
		rlVertex3f(n000.x, n000.y, n000.z); rlVertex3f(f001.x, f001.y, f001.z); rlVertex3f(f011.x, f011.y, f011.z);
		rlVertex3f(n000.x, n000.y, n000.z); rlVertex3f(f011.x, f011.y, f011.z); rlVertex3f(n010.x, n010.y, n010.z);
		rlColor4ub(ct.r, ct.g, ct.b, ct.a);
		rlVertex3f(f011.x, f011.y, f011.z); rlVertex3f(f111.x, f111.y, f111.z); rlVertex3f(n110.x, n110.y, n110.z);
		rlVertex3f(f011.x, f011.y, f011.z); rlVertex3f(n110.x, n110.y, n110.z); rlVertex3f(n010.x, n010.y, n010.z);
		rlColor4ub(cd.r, cd.g, cd.b, cd.a);
		rlVertex3f(n000.x, n000.y, n000.z); rlVertex3f(n100.x, n100.y, n100.z); rlVertex3f(f101.x, f101.y, f101.z);
		rlVertex3f(n000.x, n000.y, n000.z); rlVertex3f(f101.x, f101.y, f101.z); rlVertex3f(f001.x, f001.y, f001.z);
	rlEnd();

	if (edge.a > 0)
		DrawCubeWires(c, s.x, s.y, s.z, edge);
}

static bool ray_hit_panel(Ray ray, Matrix panel_inv, Vector2 *out_xy) {
	Ray local;
	local.position = Vector3Transform(ray.position, panel_inv);
	local.direction = Vector3Normalize(Vector3Transform(ray.direction, panel_inv));
	if (fabsf(local.direction.z) < 0.0001f) return false;
	float t = -local.position.z / local.direction.z;
	if (t <= 0.0f) return false;
	out_xy->x = local.position.x + local.direction.x * t;
	out_xy->y = -(local.position.y + local.direction.y * t);
	return true;
}

static void emit_widget_signal(const CockpitWidget *w, int32_t sig_prop, CockpitCtx *ctx) {
	const char *sig = cockpit_get_str(w, sig_prop, NULL);
	if (sig && *sig && ctx && ctx->face && ctx->surface_id)
		facade_face_send_signal_string(ctx->face, ctx->session_id, ctx->surface_id, sig, NULL);
}

void cockpit_update_input(CockpitTree *t, CockpitCtx *ctx,
                          Camera3D cam, Matrix panel_inv,
                          float panel_w, float panel_h) {
	(void)panel_w; (void)panel_h;

	Vector2 mouse = GetMousePosition();
	Ray ray = GetMouseRay(mouse, cam);
	Vector2 local_xy = { -99999.0f, -99999.0f };
	bool hit_plane = ray_hit_panel(ray, panel_inv, &local_xy);

	bool down = IsMouseButtonDown(MOUSE_BUTTON_LEFT);
	bool clicked = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
	bool released = IsMouseButtonReleased(MOUSE_BUTTON_LEFT);

	for (int i = 0; i < t->count; i++) {
		CockpitWidget *w = &t->widgets[i];
		if (w->type == WIDGET_APP || w->type == WIDGET_WINDOW || w->type == WIDGET_BOX ||
		    w->type == WIDGET_HSPACER || w->type == WIDGET_VSPACER)
			continue;

		w->hovered = hit_plane && CheckCollisionPointRec(local_xy, w->panel_rect);

		if (w->hovered && clicked)
			w->pressed = true;

		if (w->pressed && released) {
			if (w->hovered) {
				if (w->type == WIDGET_CHECKBOX) {
					uint8_t next = cockpit_get_bool(w, PROP_CHECKED, 0) ? 0 : 1;
					cockpit_set_bool(w, PROP_CHECKED, next);
					emit_widget_signal(w, PROP_ONCHANGE, ctx);
				} else if (w->type == WIDGET_RADIO) {
					cockpit_set_bool(w, PROP_CHECKED, 1);
					emit_widget_signal(w, PROP_ONCHANGE, ctx);
				} else if (w->type == WIDGET_STEPPER) {
					int64_t step = cockpit_get_int(w, PROP_STEP, 1);
					int64_t min_v = cockpit_get_int(w, PROP_MIN, 0);
					int64_t max_v = cockpit_get_int(w, PROP_MAX, 100);
					int64_t val = cockpit_get_int(w, PROP_VALUE, 0);
					float mid_x = w->panel_rect.x + w->panel_rect.width * 0.5f;
					val += (local_xy.x < mid_x) ? -step : step;
					if (val < min_v) val = min_v;
					if (val > max_v) val = max_v;
					cockpit_set_int(w, PROP_VALUE, val);
					emit_widget_signal(w, PROP_ONCHANGE, ctx);
				} else if (w->type == WIDGET_COMBOBOX) {
					int sel = (int)cockpit_get_int(w, PROP_SELECTED, 0);
					const char *opts = cockpit_get_str(w, PROP_OPTIONS, "");
					int nopts = 1;
					for (const char *p = opts; *p; p++) if (*p == ',') nopts++;
					cockpit_set_int(w, PROP_SELECTED, (sel + 1) % nopts);
					emit_widget_signal(w, PROP_ONCHANGE, ctx);
				} else if (w->type == WIDGET_SLIDER) {
					int64_t min_v = cockpit_get_int(w, PROP_MIN, 0);
					int64_t max_v = cockpit_get_int(w, PROP_MAX, 100);
					float frac = (local_xy.x - w->panel_rect.x) /
					             (w->panel_rect.width > 1.0f ? w->panel_rect.width : 1.0f);
					if (frac < 0.0f) frac = 0.0f;
					if (frac > 1.0f) frac = 1.0f;
					int64_t val = min_v + (int64_t)(frac * (float)(max_v - min_v));
					cockpit_set_int(w, PROP_VALUE, val);
					emit_widget_signal(w, PROP_ONCHANGE, ctx);
				} else {
					emit_widget_signal(w, PROP_ONCLICK, ctx);
				}
			}
			w->pressed = false;
		} else if (!down) {
			w->pressed = false;
		}

		bool checked = cockpit_get_bool(w, PROP_CHECKED, 0);
		float target_z = w->pressed ? -(w->extrusion * 0.40f) : (checked ? -1.5f : 0.0f);
		w->press_z += (target_z - w->press_z) * 0.35f;
	}
}

/* 3D geometry only — call inside BeginMode3D, before EndMode3D. */
void cockpit_draw(CockpitTree *t, Camera3D cam, Matrix panel_rot,
                  Vector3 light_dir, float panel_w, float panel_h,
                  float panel_thick) {
	(void)cam;

	rlPushMatrix();
		rlRotatef(3.5f, 1.0f, 0.0f, 0.0f);
		rlRotatef(-6.5f, 0.0f, 1.0f, 0.0f);

		draw_lit_box_local(
			(Vector3){ 0.0f, 0.0f, -panel_thick * 0.5f },
			(Vector3){ panel_w, panel_h, panel_thick },
			panel_rot, light_dir, cockpit_theme.chassis, cockpit_theme.bezel
		);
		draw_lit_box_local(
			(Vector3){ -(panel_w * 0.5f + 14.0f), 0.0f, -panel_thick * 0.5f },
			(Vector3){ 28.0f, panel_h + 16.0f, panel_thick * 0.7f },
			panel_rot, light_dir, cockpit_theme.chassis, cockpit_theme.bezel
		);
		draw_lit_box_local(
			(Vector3){ (panel_w * 0.5f + 14.0f), 0.0f, -panel_thick * 0.5f },
			(Vector3){ 28.0f, panel_h + 16.0f, panel_thick * 0.7f },
			panel_rot, light_dir, cockpit_theme.chassis, cockpit_theme.bezel
		);

		for (int i = 0; i < t->count; i++) {
			const CockpitWidget *w = &t->widgets[i];
			if (w->type == WIDGET_APP || w->type == WIDGET_WINDOW ||
			    w->type == WIDGET_BOX || w->type == WIDGET_HSPACER ||
			    w->type == WIDGET_VSPACER || w->type == WIDGET_LABEL ||
			    w->type == WIDGET_TITLE)
				continue; /* labels drawn in 2D pass */

			float cx = w->panel_rect.x + w->panel_rect.width * 0.5f;
			float cy = -(w->panel_rect.y + w->panel_rect.height * 0.5f);
			float cz = w->extrusion * 0.5f + w->press_z;

			Color col = cockpit_theme.panel;
			Color edge = (Color){ 18, 20, 24, 255 };

			if (is_button_like(w->type)) {
				edge = (Color){ 20, 28, 40, 255 };
				if (w->pressed) col = cockpit_theme.widget_press;
				else if (w->hovered) col = cockpit_theme.widget_hover;
				else col = cockpit_theme.widget;
			} else if (w->type == WIDGET_CHECKBOX || w->type == WIDGET_RADIO) {
				col = cockpit_get_bool(w, PROP_CHECKED, 0) ? cockpit_theme.accent : cockpit_theme.panel;
			} else if (w->type == WIDGET_SEPARATOR) {
				col = cockpit_theme.accent;
				edge = (Color){ 0, 0, 0, 0 };
			} else if (w->type == WIDGET_PROGRESSBAR) {
				float frac = (float)cockpit_get_int(w, PROP_VALUE, 0) / 100.0f;
				if (frac < 0) frac = 0;
				if (frac > 1) frac = 1;
				/* base slab + accent fill strip on front */
				draw_lit_box_local(
					(Vector3){ cx, cy, cz },
					(Vector3){ w->panel_rect.width, w->panel_rect.height, w->extrusion },
					panel_rot, light_dir, cockpit_theme.chassis, edge
				);
				if (frac > 0.01f) {
					float fw = w->panel_rect.width * frac;
					float fx = w->panel_rect.x + fw * 0.5f;
					draw_lit_box_local(
						(Vector3){ fx, cy, cz + 1.5f },
						(Vector3){ fw, w->panel_rect.height - 6.0f, 3.0f },
						panel_rot, light_dir, cockpit_theme.accent, (Color){ 0, 0, 0, 0 }
					);
				}
				continue;
			} else if (w->type == WIDGET_SLIDER) {
				float frac = 0.0f;
				int64_t mn = cockpit_get_int(w, PROP_MIN, 0);
				int64_t mx = cockpit_get_int(w, PROP_MAX, 100);
				int64_t vv = cockpit_get_int(w, PROP_VALUE, 0);
				if (mx > mn) frac = (float)(vv - mn) / (float)(mx - mn);
				if (frac < 0) frac = 0;
				if (frac > 1) frac = 1;
				/* rail */
				draw_lit_box_local(
					(Vector3){ cx, cy, w->extrusion * 0.25f },
					(Vector3){ w->panel_rect.width, 6.0f, 4.0f },
					panel_rot, light_dir, cockpit_theme.chassis, edge
				);
				/* knob */
				float kx = w->panel_rect.x + w->panel_rect.width * frac;
				draw_lit_box_local(
					(Vector3){ kx, cy, w->extrusion * 0.5f + 2.0f },
					(Vector3){ 14.0f, w->panel_rect.height, 10.0f },
					panel_rot, light_dir,
					w->hovered ? cockpit_theme.widget_hover : cockpit_theme.widget,
					edge
				);
				continue;
			}

			draw_lit_box_local(
				(Vector3){ cx, cy, cz },
				(Vector3){ w->panel_rect.width, w->panel_rect.height, w->extrusion },
				panel_rot, light_dir, col, edge
			);
		}
	rlPopMatrix();
}

/* Project centres to screen once. Fixed pitch/yaw/camera ⇒ positions only
 * change when the window resizes (or the tree re-lays out). */
void cockpit_project(CockpitTree *t, Camera3D cam, Matrix panel_rot) {
	for (int i = 0; i < t->count; i++) {
		CockpitWidget *w = &t->widgets[i];
		if (w->type == WIDGET_APP || w->type == WIDGET_WINDOW ||
		    w->type == WIDGET_BOX || w->type == WIDGET_HSPACER ||
		    w->type == WIDGET_VSPACER || w->type == WIDGET_SEPARATOR)
			continue;

		float cx = w->panel_rect.x + w->panel_rect.width * 0.5f;
		float cy = -(w->panel_rect.y + w->panel_rect.height * 0.5f);
		float front_z = (w->type == WIDGET_LABEL || w->type == WIDGET_TITLE)
		                ? 1.0f
		                : (w->extrusion + 0.5f);

		Vector3 p_world = Vector3Transform((Vector3){ cx, cy, front_z }, panel_rot);
		Vector2 sp = GetWorldToScreen(p_world, cam);
		w->sx = sp.x;
		w->sy = sp.y;
		w->projected = 1;
	}
}

/* 2D labels — after EndMode3D; uses precomputed sx/sy */
void cockpit_draw_labels(CockpitTree *t) {
	int fs = (int)cockpit_theme.font_size;
	if (fs < 8) fs = 12;

	for (int i = 0; i < t->count; i++) {
		const CockpitWidget *w = &t->widgets[i];
		if (!w->projected) continue;
		if (w->type == WIDGET_APP || w->type == WIDGET_WINDOW ||
		    w->type == WIDGET_BOX || w->type == WIDGET_HSPACER ||
		    w->type == WIDGET_VSPACER || w->type == WIDGET_SEPARATOR)
			continue;

		char disp[320];
		widget_display(w, disp, sizeof(disp));
		if (!disp[0]) continue;

		/* press_z only nudges depth at draw time — screen XY is fixed */
		int tx = (int)w->sx - MeasureText(disp, fs) / 2;
		int ty = (int)w->sy - fs / 2;

		DrawText(disp, tx + 1, ty + 1, fs, (Color){ 0, 0, 0, 160 });
		DrawText(disp, tx, ty, fs, cockpit_theme.text);
	}
}
