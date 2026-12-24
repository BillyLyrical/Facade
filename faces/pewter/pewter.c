/* pewter.c — tree storage (trinket mirror, no GLib) */

#include "pewter.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Prop strings are heap so a 3KB brochure body is not truncated to 256. */
static void prop_clear_val(PewProp *p)
{
	if (p && p->type == TAG_STRING) {
		free(p->val.s);
		p->val.s = NULL;
	}
}

void pew_tree_init(PewTree *tree)
{
	/* Free first — rebuilds call this on a live tree. */
	if (tree) {
		for (int i = 0; i < tree->count; i++) {
			PewWidget *w = &tree->widgets[i];
			for (int j = 0; j < w->prop_count; j++)
				prop_clear_val(&w->props[j]);
		}
	}
	memset(tree, 0, sizeof *tree);
}

PewWidget *pew_add(PewTree *tree, uint32_t id, int32_t type)
{
	PewWidget *w = pew_find(tree, id);
	if (w) {
		w->type = type;
		return w;
	}
	if (tree->count >= PEW_MAX_WIDGETS)
		return NULL;
	w = &tree->widgets[tree->count++];
	memset(w, 0, sizeof *w);
	w->id = id;
	w->type = type;
	w->visible = 1;
	return w;
}

PewWidget *pew_find(PewTree *tree, uint32_t id)
{
	for (int i = 0; i < tree->count; i++)
		if (tree->widgets[i].id == id)
			return &tree->widgets[i];
	return NULL;
}

static PewProp *prop_slot(PewWidget *w, int32_t key)
{
	for (int i = 0; i < w->prop_count; i++)
		if (w->props[i].key == key)
			return &w->props[i];
	if (w->prop_count >= PEW_MAX_PROPS)
		return NULL;
	PewProp *p = &w->props[w->prop_count++];
	memset(p, 0, sizeof *p);
	p->key = key;
	return p;
}

void pew_set_str_n(PewWidget *w, int32_t key, const void *val, size_t len)
{
	PewProp *p = prop_slot(w, key);
	if (!p) return;
	prop_clear_val(p);
	p->type = TAG_STRING;
	if (!val || !len) {
		p->val.s = calloc(1, 1);
		return;
	}
	p->val.s = malloc(len + 1);
	if (!p->val.s) return;
	memcpy(p->val.s, val, len);
	p->val.s[len] = '\0';
}

void pew_set_str(PewWidget *w, int32_t key, const char *val)
{
	pew_set_str_n(w, key, val, val ? strlen(val) : 0);
}

void pew_set_int(PewWidget *w, int32_t key, int64_t val)
{
	PewProp *p = prop_slot(w, key);
	if (!p) return;
	prop_clear_val(p);
	p->type = TAG_INT;
	p->val.i = val;
}

void pew_set_bool(PewWidget *w, int32_t key, uint8_t val)
{
	PewProp *p = prop_slot(w, key);
	if (!p) return;
	prop_clear_val(p);
	p->type = TAG_BOOL;
	p->val.b = val;
}

PewProp *pew_get_prop(PewWidget *w, int32_t key)
{
	if (!w) return NULL;
	for (int i = 0; i < w->prop_count; i++)
		if (w->props[i].key == key)
			return &w->props[i];
	return NULL;
}

const char *pew_get_str(const PewWidget *w, int32_t key, const char *def)
{
	if (!w) return def;
	for (int i = 0; i < w->prop_count; i++)
		if (w->props[i].key == key)
			return w->props[i].val.s ? w->props[i].val.s : def;
	return def;
}

int64_t pew_get_int(const PewWidget *w, int32_t key, int64_t def)
{
	if (!w) return def;
	for (int i = 0; i < w->prop_count; i++)
		if (w->props[i].key == key)
			return w->props[i].val.i;
	return def;
}

uint8_t pew_get_bool(const PewWidget *w, int32_t key, uint8_t def)
{
	if (!w) return def;
	for (int i = 0; i < w->prop_count; i++)
		if (w->props[i].key == key)
			return w->props[i].val.b;
	return def;
}

void pew_add_bind(PewWidget *w, int32_t pkey, uint8_t btype, const char *var)
{
	if (!w || !var || w->bind_count >= PEW_MAX_BINDS)
		return;
	PewBind *b = &w->binds[w->bind_count++];
	b->pkey = pkey;
	b->btype = btype;
	snprintf(b->var, sizeof b->var, "%s", var);
}

PewWidget *pew_find_bound(PewTree *tree, const char *var, int32_t *pkey_out)
{
	if (!tree || !var)
		return NULL;
	for (int i = 0; i < tree->count; i++) {
		PewWidget *w = &tree->widgets[i];
		for (int j = 0; j < w->bind_count; j++) {
			if (strcmp(w->binds[j].var, var) == 0) {
				if (pkey_out)
					*pkey_out = w->binds[j].pkey;
				return w;
			}
		}
	}
	return NULL;
}
