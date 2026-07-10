#ifndef RAPTURE_WIDGET_H
#define RAPTURE_WIDGET_H

#include "rapture.h"
#include "../../masque/src/masqued/parse/opcodes.h"
#include "../../masque/src/face/face.h"

#define FONT_BODY 0

typedef void (*RenderFn)(RaptureWidget *w);

void render_children(RaptureWidget *w);
void render_table_init(RenderFn *table);
void render_set_tree(RaptureTree *tree);
void render_set_face(masque_face_conn_t *face, uint16_t surface_id);
int  render_init(RaptureWidget *root, masque_face_conn_t *face);
void render_loop(RaptureTree *tree, masque_face_conn_t *face, uint16_t surface_id);
void render_apply_stylesheet(uint8_t dialect, const char *content, uint32_t len);

#endif
