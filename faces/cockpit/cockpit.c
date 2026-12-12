/* cockpit.c */
/* cockpit — flat widget tree storage (veneer.c pattern) */

#include "cockpit.h"
#include <stdio.h>
#include <string.h>

void cockpit_tree_init(CockpitTree *tree) {
	memset(tree, 0, sizeof(CockpitTree));
}

CockpitWidget *cockpit_add(CockpitTree *tree, uint32_t id, int32_t type) {
	if (tree->count >= COCKPIT_MAX_WIDGETS) return NULL;
	CockpitWidget *w = &tree->widgets[tree->count++];
	memset(w, 0, sizeof(CockpitWidget));
	w->id = id;
	w->type = type;
	w->extrusion = 14.0f;
	return w;
}

CockpitWidget *cockpit_find(CockpitTree *tree, uint32_t id) {
	for (int i = 0; i < tree->count; i++)
		if (tree->widgets[i].id == id) return &tree->widgets[i];
	return NULL;
}

static int prop_idx(const CockpitWidget *w, int32_t key) {
	for (int i = 0; i < w->prop_count; i++)
		if (w->props[i].key == key) return i;
	return -1;
}

void cockpit_set_str(CockpitWidget *w, int32_t key, const char *val) {
	int i = prop_idx(w, key);
	if (i < 0) {
		if (w->prop_count >= COCKPIT_MAX_PROPS) return;
		i = w->prop_count++;
		w->props[i].key = key;
	}
	w->props[i].type = TAG_STRING;
	w->props[i].val.s[0] = '\0';
	if (val) {
		/* snprintf: bound + truncation check (see AGENTS.md) */
		int rc = snprintf(w->props[i].val.s, COCKPIT_MAX_STR, "%s", val);
		if (rc < 0 || (size_t)rc >= COCKPIT_MAX_STR)
			w->props[i].val.s[COCKPIT_MAX_STR - 1] = '\0';
	}
}

void cockpit_set_int(CockpitWidget *w, int32_t key, int64_t val) {
	int i = prop_idx(w, key);
	if (i < 0) {
		if (w->prop_count >= COCKPIT_MAX_PROPS) return;
		i = w->prop_count++;
		w->props[i].key = key;
	}
	w->props[i].type = TAG_INT;
	w->props[i].val.i = val;
}

void cockpit_set_bool(CockpitWidget *w, int32_t key, uint8_t val) {
	int i = prop_idx(w, key);
	if (i < 0) {
		if (w->prop_count >= COCKPIT_MAX_PROPS) return;
		i = w->prop_count++;
		w->props[i].key = key;
	}
	w->props[i].type = TAG_BOOL;
	w->props[i].val.b = val ? 1 : 0;
}

const char *cockpit_get_str(const CockpitWidget *w, int32_t key, const char *def) {
	int i = prop_idx(w, key);
	return (i >= 0 && w->props[i].type == TAG_STRING) ? w->props[i].val.s : def;
}

int64_t cockpit_get_int(const CockpitWidget *w, int32_t key, int64_t def) {
	int i = prop_idx(w, key);
	if (i < 0) return def;
	if (w->props[i].type == TAG_INT) return w->props[i].val.i;
	if (w->props[i].type == TAG_FLOAT) return (int64_t)w->props[i].val.f;
	return def;
}

uint8_t cockpit_get_bool(const CockpitWidget *w, int32_t key, uint8_t def) {
	int i = prop_idx(w, key);
	if (i < 0) return def;
	if (w->props[i].type == TAG_BOOL) return w->props[i].val.b;
	if (w->props[i].type == TAG_INT) return w->props[i].val.i != 0 ? 1 : 0;
	return def;
}
