/* flintlock.cpp — tree storage (pure data, no FLTK) */
#include "flintlock.h"
#include <cstring>

void flintlock_tree_init(FlintlockTree *tree) {
	memset(tree, 0, sizeof(*tree));
}

FlintlockWidget *flintlock_add(FlintlockTree *tree, uint32_t id, int32_t type) {
	if (tree->count >= FLINTLOCK_MAX_WIDGETS) return nullptr;
	FlintlockWidget *w = &tree->widgets[tree->count++];
	memset(w, 0, sizeof(*w));
	w->id = id;
	w->type = type;
	return w;
}

FlintlockWidget *flintlock_find(FlintlockTree *tree, uint32_t id) {
	for (int i = 0; i < tree->count; i++)
		if (tree->widgets[i].id == id) return &tree->widgets[i];
	return nullptr;
}

static int prop_idx(const FlintlockWidget *w, int32_t key) {
	for (int i = 0; i < w->prop_count; i++)
		if (w->props[i].key == key) return i;
	return -1;
}

void flintlock_set_str(FlintlockWidget *w, int32_t key, const char *val) {
	int i = prop_idx(w, key);
	if (i < 0) {
		if (w->prop_count >= FLINTLOCK_MAX_PROPS) return;
		i = w->prop_count++;
		w->props[i].key = key;
	}
	w->props[i].type = TAG_STRING;
	if (val) {
		strncpy(w->props[i].val.s, val, FLINTLOCK_MAX_STR - 1);
		w->props[i].val.s[FLINTLOCK_MAX_STR - 1] = '\0';
	} else {
		w->props[i].val.s[0] = '\0';
	}
}

void flintlock_set_int(FlintlockWidget *w, int32_t key, int64_t val) {
	int i = prop_idx(w, key);
	if (i < 0) {
		if (w->prop_count >= FLINTLOCK_MAX_PROPS) return;
		i = w->prop_count++;
		w->props[i].key = key;
	}
	w->props[i].type = TAG_INT;
	w->props[i].val.i = val;
}

void flintlock_set_bool(FlintlockWidget *w, int32_t key, uint8_t val) {
	int i = prop_idx(w, key);
	if (i < 0) {
		if (w->prop_count >= FLINTLOCK_MAX_PROPS) return;
		i = w->prop_count++;
		w->props[i].key = key;
	}
	w->props[i].type = TAG_BOOL;
	w->props[i].val.b = val;
}

const char *flintlock_get_str(const FlintlockWidget *w, int32_t key, const char *def) {
	int i = prop_idx(w, key);
	return (i >= 0 && w->props[i].type == TAG_STRING) ? w->props[i].val.s : def;
}

int64_t flintlock_get_int(const FlintlockWidget *w, int32_t key, int64_t def) {
	int i = prop_idx(w, key);
	return (i >= 0 && w->props[i].type == TAG_INT) ? w->props[i].val.i : def;
}

uint8_t flintlock_get_bool(const FlintlockWidget *w, int32_t key, uint8_t def) {
	int i = prop_idx(w, key);
	return (i >= 0 && w->props[i].type == TAG_BOOL) ? w->props[i].val.b : def;
}
