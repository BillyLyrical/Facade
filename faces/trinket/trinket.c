/* trinket.c — tree storage + string builder (veneer mirror, no GLib) */

#include "trinket.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── string builder ── */

void trinket_sb_init(TrinkSb *sb) {
	sb->cap = 256;
	sb->len = 0;
	sb->buf = malloc(sb->cap);
	if (sb->buf) sb->buf[0] = '\0';
}

static void sb_reserve(TrinkSb *sb, size_t extra) {
	if (!sb->buf) trinket_sb_init(sb);
	if (!sb->buf) return;
	if (sb->len + extra + 1 <= sb->cap) return;
	size_t cap = sb->cap;
	while (sb->len + extra + 1 > cap) cap *= 2;
	char *b = realloc(sb->buf, cap);
	if (!b) return;
	sb->buf = b;
	sb->cap = cap;
}

void trinket_sb_append(TrinkSb *sb, const char *s) {
	if (!s) return;
	trinket_sb_appendn(sb, s, strlen(s));
}

void trinket_sb_appendn(TrinkSb *sb, const char *s, size_t n) {
	if (!s || !n) return;
	sb_reserve(sb, n);
	if (!sb->buf) return;
	memcpy(sb->buf + sb->len, s, n);
	sb->len += n;
	sb->buf[sb->len] = '\0';
}

void trinket_sb_appendf(TrinkSb *sb, const char *fmt, ...) {
	char tmp[512];
	va_list ap;
	va_start(ap, fmt);
	int n = vsnprintf(tmp, sizeof tmp, fmt, ap);
	va_end(ap);
	if (n < 0) return;
	if ((size_t)n < sizeof tmp) {
		trinket_sb_appendn(sb, tmp, (size_t)n);
		return;
	}
	/* Rare long value: format on the heap. */
	char *big = malloc((size_t)n + 1);
	if (!big) return;
	va_start(ap, fmt);
	vsnprintf(big, (size_t)n + 1, fmt, ap);
	va_end(ap);
	trinket_sb_appendn(sb, big, (size_t)n);
	free(big);
}

/* Tcl double-quoted word. Everything that could start a substitution is
 * escaped, so the result is a literal wherever it lands in a script. */
void trinket_sb_append_quoted(TrinkSb *sb, const char *s) {
	if (!s) s = "";
	trinket_sb_appendn(sb, "\"", 1);
	for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
		switch (*p) {
		case '"':  trinket_sb_append(sb, "\\\""); break;
		case '\\': trinket_sb_append(sb, "\\\\"); break;
		case '$':  trinket_sb_append(sb, "\\$"); break;
		case '[':  trinket_sb_append(sb, "\\["); break;
		case ']':  trinket_sb_append(sb, "\\]"); break;
		case '\n': trinket_sb_append(sb, "\\n"); break;
		case '\r': trinket_sb_append(sb, "\\r"); break;
		case '\t': trinket_sb_append(sb, "\\t"); break;
		default:   trinket_sb_appendn(sb, (const char *)p, 1); break;
		}
	}
	trinket_sb_appendn(sb, "\"", 1);
}

void trinket_sb_free(TrinkSb *sb) {
	free(sb->buf);
	sb->buf = NULL;
	sb->len = sb->cap = 0;
}

/* ── tree storage ── */

void trinket_tree_init(TrinkTree *tree) {
	memset(tree, 0, sizeof *tree);
}

TrinkWidget *trinket_add(TrinkTree *tree, uint32_t id, int32_t type) {
	if (tree->count >= TRINKET_MAX_WIDGETS) return NULL;
	TrinkWidget *w = &tree->widgets[tree->count++];
	memset(w, 0, sizeof *w);
	w->id = id;
	w->type = type;
	return w;
}

TrinkWidget *trinket_find(TrinkTree *tree, uint32_t id) {
	for (int i = 0; i < tree->count; i++)
		if (tree->widgets[i].id == id) return &tree->widgets[i];
	return NULL;
}

static int prop_idx(const TrinkWidget *w, int32_t key) {
	for (int i = 0; i < w->prop_count; i++)
		if (w->props[i].key == key) return i;
	return -1;
}

void trinket_set_str(TrinkWidget *w, int32_t key, const char *val) {
	int i = prop_idx(w, key);
	if (i < 0) {
		if (w->prop_count >= TRINKET_MAX_PROPS) return;
		i = w->prop_count++;
		w->props[i].key = key;
	}
	w->props[i].type = TAG_STRING;
	if (val) {
		strncpy(w->props[i].val.s, val, TRINKET_MAX_STR - 1);
		w->props[i].val.s[TRINKET_MAX_STR - 1] = '\0';
	} else {
		w->props[i].val.s[0] = '\0';
	}
}

void trinket_set_int(TrinkWidget *w, int32_t key, int64_t val) {
	int i = prop_idx(w, key);
	if (i < 0) {
		if (w->prop_count >= TRINKET_MAX_PROPS) return;
		i = w->prop_count++;
		w->props[i].key = key;
	}
	w->props[i].type = TAG_INT;
	w->props[i].val.i = val;
}

void trinket_set_bool(TrinkWidget *w, int32_t key, uint8_t val) {
	int i = prop_idx(w, key);
	if (i < 0) {
		if (w->prop_count >= TRINKET_MAX_PROPS) return;
		i = w->prop_count++;
		w->props[i].key = key;
	}
	w->props[i].type = TAG_BOOL;
	w->props[i].val.b = val;
}

const char *trinket_get_str(const TrinkWidget *w, int32_t key, const char *def) {
	int i = prop_idx(w, key);
	return (i >= 0 && w->props[i].type == TAG_STRING) ? w->props[i].val.s : def;
}

int64_t trinket_get_int(const TrinkWidget *w, int32_t key, int64_t def) {
	int i = prop_idx(w, key);
	return (i >= 0 && w->props[i].type == TAG_INT) ? w->props[i].val.i : def;
}

uint8_t trinket_get_bool(const TrinkWidget *w, int32_t key, uint8_t def) {
	int i = prop_idx(w, key);
	return (i >= 0 && w->props[i].type == TAG_BOOL) ? w->props[i].val.b : def;
}
