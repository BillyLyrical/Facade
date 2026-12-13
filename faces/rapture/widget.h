#ifndef RAPTURE_WIDGET_H
#define RAPTURE_WIDGET_H

#include "rapture.h"
#include "../../facade/src/broker/parse/opcodes.h"
#include "../../facade/src/face/face.h"

#define FONT_BODY 0

#define RAPTURE_MAX_OS_WINDOWS 8

typedef void (*RenderFn)(RaptureWidget *w);

void render_children(RaptureWidget *w);
void render_table_init(RenderFn *table);
void render_set_tree(RaptureTree *tree);
void render_set_face(facade_face_conn_t *face, uint16_t session_id, uint16_t surface_id);
int  render_init(RaptureWidget *root, facade_face_conn_t *face);
void render_loop(RaptureTree *tree, facade_face_conn_t *face, uint16_t session_id, uint16_t surface_id);
void render_hide(void);
void render_show(void);
void render_apply_stylesheet(uint8_t dialect, const char *content, uint32_t len);

/* Per-window input snapshot for widget code. Raylib only tracks the primary
 * OS window; secondaries are GLFW windows. Set before each window's layout. */
int  render_input_down(void);
int  render_input_pressed(void);
void render_input_hand(void);

#endif
