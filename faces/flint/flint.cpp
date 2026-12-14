/* flint.cpp — tree storage (pure data, no FLTK) */
#include "flint.h"
#include <cstring>

void flint_tree_init(FlintTree *tree) {
	memset(tree, 0, sizeof(*tree));
}

FlintWidget *flint_add(FlintTree *tree, uint32_t id, int32_t type) {
	if (tree->count >= FLINT_MAX_WIDGETS) return nullptr;
	FlintWidget *w = &tree->widgets[tree->count++];
	memset(w, 0, sizeof(*w));
	w->id = id;
	w->type = type;
	return w;
}

FlintWidget *flint_find(FlintTree *tree, uint32_t id) {
	for (int i = 0; i < tree->count; i++)
		if (tree->widgets[i].id == id) return &tree->widgets[i];
	return nullptr;
}

static int prop_idx(const FlintWidget *w, int32_t key) {
	for (int i = 0; i < w->prop_count; i++)
		if (w->props[i].key == key) return i;
	return -1;
}

void flint_set_str(FlintWidget *w, int32_t key, const char *val) {
	int i = prop_idx(w, key);
	if (i < 0) {
		if (w->prop_count >= FLINT_MAX_PROPS) return;
		i = w->prop_count++;
		w->props[i].key = key;
	}
	w->props[i].type = TAG_STRING;
	if (val) {
		strncpy(w->props[i].val.s, val, FLINT_MAX_STR - 1);
		w->props[i].val.s[FLINT_MAX_STR - 1] = '\0';
	} else {
		w->props[i].val.s[0] = '\0';
	}
}

void flint_set_int(FlintWidget *w, int32_t key, int64_t val) {
	int i = prop_idx(w, key);
	if (i < 0) {
		if (w->prop_count >= FLINT_MAX_PROPS) return;
		i = w->prop_count++;
		w->props[i].key = key;
	}
	w->props[i].type = TAG_INT;
	w->props[i].val.i = val;
}

void flint_set_bool(FlintWidget *w, int32_t key, uint8_t val) {
	int i = prop_idx(w, key);
	if (i < 0) {
		if (w->prop_count >= FLINT_MAX_PROPS) return;
		i = w->prop_count++;
		w->props[i].key = key;
	}
	w->props[i].type = TAG_BOOL;
	w->props[i].val.b = val;
}

const char *flint_get_str(const FlintWidget *w, int32_t key, const char *def) {
	int i = prop_idx(w, key);
	return (i >= 0 && w->props[i].type == TAG_STRING) ? w->props[i].val.s : def;
}

int64_t flint_get_int(const FlintWidget *w, int32_t key, int64_t def) {
	int i = prop_idx(w, key);
	return (i >= 0 && w->props[i].type == TAG_INT) ? w->props[i].val.i : def;
}

uint8_t flint_get_bool(const FlintWidget *w, int32_t key, uint8_t def) {
	int i = prop_idx(w, key);
	return (i >= 0 && w->props[i].type == TAG_BOOL) ? w->props[i].val.b : def;
}
