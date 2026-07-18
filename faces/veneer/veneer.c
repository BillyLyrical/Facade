#include "veneer.h"
#include <string.h>

void veneer_tree_init(VeneerTree *tree) {
	memset(tree, 0, sizeof(VeneerTree));
}

VeneerWidget *veneer_add(VeneerTree *tree, uint32_t id, int32_t type) {
	if (tree->count >= VENEER_MAX_WIDGETS) return NULL;
	VeneerWidget *w = &tree->widgets[tree->count++];
	memset(w, 0, sizeof(VeneerWidget));
	w->id = id;
	w->type = type;
	return w;
}

VeneerWidget *veneer_find(VeneerTree *tree, uint32_t id) {
	for (int i = 0; i < tree->count; i++)
		if (tree->widgets[i].id == id) return &tree->widgets[i];
	return NULL;
}

static int prop_idx(const VeneerWidget *w, int32_t key) {
	for (int i = 0; i < w->prop_count; i++)
		if (w->props[i].key == key) return i;
	return -1;
}

void veneer_set_str(VeneerWidget *w, int32_t key, const char *val) {
	int i = prop_idx(w, key);
	if (i < 0) { if (w->prop_count >= VENEER_MAX_PROPS) return; i = w->prop_count++; w->props[i].key = key; }
	w->props[i].type = TAG_STRING;
	if (val) strncpy(w->props[i].val.s, val, VENEER_MAX_STR - 1);
}

void veneer_set_int(VeneerWidget *w, int32_t key, int64_t val) {
	int i = prop_idx(w, key);
	if (i < 0) { if (w->prop_count >= VENEER_MAX_PROPS) return; i = w->prop_count++; w->props[i].key = key; }
	w->props[i].type = TAG_INT;
	w->props[i].val.i = val;
}

void veneer_set_bool(VeneerWidget *w, int32_t key, uint8_t val) {
	int i = prop_idx(w, key);
	if (i < 0) { if (w->prop_count >= VENEER_MAX_PROPS) return; i = w->prop_count++; w->props[i].key = key; }
	w->props[i].type = TAG_BOOL;
	w->props[i].val.b = val;
}

const char *veneer_get_str(const VeneerWidget *w, int32_t key, const char *def) {
	int i = prop_idx(w, key);
	return (i >= 0 && w->props[i].type == TAG_STRING) ? w->props[i].val.s : def;
}

int64_t veneer_get_int(const VeneerWidget *w, int32_t key, int64_t def) {
	int i = prop_idx(w, key);
	return (i >= 0 && w->props[i].type == TAG_INT) ? w->props[i].val.i : def;
}

uint8_t veneer_get_bool(const VeneerWidget *w, int32_t key, uint8_t def) {
	int i = prop_idx(w, key);
	return (i >= 0 && w->props[i].type == TAG_BOOL) ? w->props[i].val.b : def;
}
