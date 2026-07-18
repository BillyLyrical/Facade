#include "rapture.h"
#include <string.h>

void rapture_tree_init(RaptureTree *tree) {
	memset(tree, 0, sizeof(RaptureTree));
}

RaptureWidget *rapture_add(RaptureTree *tree, uint32_t id, int32_t type) {
	if (tree->count >= RAPTURE_MAX_WIDGETS) return NULL;
	RaptureWidget *w = &tree->widgets[tree->count++];
	memset(w, 0, sizeof(RaptureWidget));
	w->id = id;
	w->type = type;
	return w;
}

RaptureWidget *rapture_find(RaptureTree *tree, uint32_t id) {
	for (int i = 0; i < tree->count; i++)
		if (tree->widgets[i].id == id) return &tree->widgets[i];
	return NULL;
}

static int prop_idx(const RaptureWidget *w, int32_t key) {
	for (int i = 0; i < w->prop_count; i++)
		if (w->props[i].key == key) return i;
	return -1;
}

void rapture_set_str(RaptureWidget *w, int32_t key, const char *val) {
	int i = prop_idx(w, key);
	if (i < 0) { if (w->prop_count >= RAPTURE_MAX_PROPS) return; i = w->prop_count++; w->props[i].key = key; }
	w->props[i].type = 1;
	if (val) strncpy(w->props[i].val.s, val, RAPTURE_MAX_STR - 1);
}

void rapture_set_int(RaptureWidget *w, int32_t key, int64_t val) {
	int i = prop_idx(w, key);
	if (i < 0) { if (w->prop_count >= RAPTURE_MAX_PROPS) return; i = w->prop_count++; w->props[i].key = key; }
	w->props[i].type = 2;
	w->props[i].val.i = val;
}

void rapture_set_bool(RaptureWidget *w, int32_t key, uint8_t val) {
	int i = prop_idx(w, key);
	if (i < 0) { if (w->prop_count >= RAPTURE_MAX_PROPS) return; i = w->prop_count++; w->props[i].key = key; }
	w->props[i].type = 4;
	w->props[i].val.b = val;
}

const char *rapture_get_str(const RaptureWidget *w, int32_t key, const char *def) {
	int i = prop_idx(w, key);
	return (i >= 0 && w->props[i].type == 1) ? w->props[i].val.s : def;
}

int64_t rapture_get_int(const RaptureWidget *w, int32_t key, int64_t def) {
	int i = prop_idx(w, key);
	return (i >= 0 && w->props[i].type == 2) ? w->props[i].val.i : def;
}

uint8_t rapture_get_bool(const RaptureWidget *w, int32_t key, uint8_t def) {
	int i = prop_idx(w, key);
	return (i >= 0 && w->props[i].type == 4) ? w->props[i].val.b : def;
}
