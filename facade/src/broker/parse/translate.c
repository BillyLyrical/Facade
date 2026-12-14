/* translate.c */
/* Translation pass: replace @key references with translated strings */
/* Runs between validate and emit. */

#define _POSIX_C_SOURCE 200809L
#include "parser.h"
#include "../../log.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* Widget opcodes */
#include "opcodes.h"

/* key→value map tagged with optional block language.
 * langs[i]==NULL means no language("…") on that Translate block → source default. */
typedef struct {
	char **langs;
	char **keys;
	char **values;
	uint32_t count;
	uint32_t cap;
} TransMap;

static void trans_map_init(TransMap *m) {
	m->langs = NULL;
	m->keys = NULL;
	m->values = NULL;
	m->count = 0;
	m->cap = 0;
}

static void trans_map_add(TransMap *m, const char *lang, const char *key, const char *value) {
	if (m->count >= m->cap) {
		uint32_t cap = m->cap ? m->cap * 2 : 16;
		char **ll = realloc(m->langs, cap * sizeof(char *));
		char **kk = realloc(m->keys, cap * sizeof(char *));
		char **vv = realloc(m->values, cap * sizeof(char *));
		if (!ll || !kk || !vv) { free(ll); free(kk); free(vv); return; }
		m->langs = ll;
		m->keys = kk;
		m->values = vv;
		m->cap = cap;
	}
	m->langs[m->count] = lang ? strdup(lang) : NULL;
	m->keys[m->count] = strdup(key);
	m->values[m->count] = strdup(value);
	m->count++;
}

/* Prefer target_lang block; else source_lang or unspecified (source default). */
static const char *trans_map_lookup(const TransMap *m, const char *key,
                                    const char *source_lang, const char *target_lang) {
	if (target_lang) {
		for (uint32_t i = 0; i < m->count; i++) {
			if (m->langs[i] && strcmp(m->langs[i], target_lang) == 0 &&
			    strcmp(m->keys[i], key) == 0)
				return m->values[i];
		}
	}
	for (uint32_t i = 0; i < m->count; i++) {
		if (m->langs[i] == NULL) {
			if (strcmp(m->keys[i], key) == 0)
				return m->values[i];
		} else if (source_lang && strcmp(m->langs[i], source_lang) == 0 &&
		           strcmp(m->keys[i], key) == 0) {
			return m->values[i];
		}
	}
	return NULL;
}

static void trans_map_free(TransMap *m) {
	for (uint32_t i = 0; i < m->count; i++) {
		free(m->langs[i]);
		free(m->keys[i]);
		free(m->values[i]);
	}
	free(m->langs);
	free(m->keys);
	free(m->values);
}

/* Walk Translate blocks: language() tags the block; @key entries are translate_key. */
static void collect_translations(const FacadeTree *tree, uint32_t node_idx, TransMap *map) {
	const FacadeNode *node = &tree->nodes[node_idx];

	if (node->opcode == WIDGET_TRANSLATE) {
		const char *block_lang = NULL;
		for (uint32_t i = 0; i < tree->prop_count; i++) {
			const FacadeProperty *prop = &tree->props[i];
			if (prop->node_idx != node_idx || prop->val.type != FACADE_VAL_STRING ||
			    !prop->val.as.s)
				continue;
			if (prop->opcode == PROP_LANGUAGE)
				block_lang = prop->val.as.s;
		}
		for (uint32_t i = 0; i < tree->prop_count; i++) {
			const FacadeProperty *prop = &tree->props[i];
			if (prop->node_idx != node_idx || prop->opcode != PROP_TRANSLATE_KEY ||
			    prop->val.type != FACADE_VAL_STRING || !prop->val.as.s)
				continue;
			/* val.as.s is compound: "key\0value" */
			const char *key = prop->val.as.s;
			const char *val = key + strlen(key) + 1;
			trans_map_add(map, block_lang, key, val);
		}
	}

	for (uint32_t i = 0; i < node->child_count; i++)
		collect_translations(tree, tree->children[node->child_start + i], map);
}

/* Replace @key references in a string value */
static char *replace_at_keys(const char *s, const TransMap *map,
                             TranslationLookupFn lookup,
                             const char *source_lang, const char *target_lang,
                             void *ud) {
	/* Fast path: no @ in string */
	if (!strchr(s, '@')) return strdup(s);

	/* Count @ occurrences to estimate buffer size */
	uint32_t at_count = 0;
	for (const char *p = s; *p; p++) {
		if (*p == '@') at_count++;
	}

	/* Conservative buffer: original length + extra space for replacements */
	uint32_t buf_cap = (uint32_t)strlen(s) + at_count * 128 + 1;
	char *buf = malloc(buf_cap);
	if (!buf) return strdup(s);

	const char *src = s;
	char *dst = buf;

	while (*src) {
		if (*src == '@') {
			src++; /* skip @ */
			/* Read key name (alphanumeric + underscore) */
			char key[128];
			int klen = 0;
			while (*src && (isalnum((unsigned char)*src) || *src == '_') && klen < 127)
				key[klen++] = *src++;
			key[klen] = '\0';

			/* Look up translation — DB (store) first, then Blueprint map */
			const char *translated = NULL;
			if (lookup)
				translated = lookup(source_lang, target_lang, key, ud);
			if (!translated)
				translated = trans_map_lookup(map, key, source_lang, target_lang);
			if (translated) {
				uint32_t tlen = (uint32_t)strlen(translated);
				memcpy(dst, translated, tlen);
				dst += tlen;
			} else {
				/* Keep original @key */
				*dst++ = '@';
				memcpy(dst, key, klen);
				dst += klen;
			}
		} else {
			*dst++ = *src++;
		}
	}
	*dst = '\0';
	return buf;
}

/* Replace @key in a single property value if it's a string */
static void translate_prop(FacadeProperty *prop, const TransMap *map,
                           TranslationLookupFn lookup,
                           const char *source_lang, const char *target_lang,
                           void *ud) {
	if (prop->val.type != FACADE_VAL_STRING || !prop->val.as.s) return;
	if (!strchr(prop->val.as.s, '@')) return;

	char *translated = replace_at_keys(prop->val.as.s, map, lookup,
	                                    source_lang, target_lang, ud);
	free(prop->val.as.s);
	prop->val.as.s = translated;
}

/* Recursively translate all string properties in the tree */
static void translate_tree(FacadeTree *tree, uint32_t node_idx,
                           const TransMap *map,
                           TranslationLookupFn lookup,
                           const char *source_lang, const char *target_lang,
                           void *ud) {
	FacadeNode *node = &tree->nodes[node_idx];

	/* Skip properties of Translate blocks — they're metadata */
	if (node->opcode != WIDGET_TRANSLATE) {
		for (uint32_t i = 0; i < tree->prop_count; i++) {
			if (tree->props[i].node_idx == node_idx)
				translate_prop(&tree->props[i], map,
				                lookup, source_lang, target_lang, ud);
		}
	}

	for (uint32_t i = 0; i < node->child_count; i++)
		translate_tree(tree, tree->children[node->child_start + i],
		                map, lookup, source_lang, target_lang, ud);
}

/* --- Public API --- */

FacadeTree *facade_translate(FacadeTree *tree,
                             const char *source_lang,
                             const char *target_lang,
                             TranslationLookupFn lookup,
                             void *ud) {
	if (!tree) return NULL;

	/* Collect all Translate blocks into a map */
	TransMap map;
	trans_map_init(&map);
	collect_translations(tree, tree->root_idx, &map);

	/* If no translations found and no lookup callback, nothing to do */
	if (map.count == 0 && !lookup) {
		trans_map_free(&map);
		return tree;
	}

	/* Translate all string properties */
	translate_tree(tree, tree->root_idx, &map, lookup,
	                source_lang, target_lang, ud);

	trans_map_free(&map);
	return tree;
}
