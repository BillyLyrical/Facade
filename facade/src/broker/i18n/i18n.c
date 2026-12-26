/* i18n.c */
/* Standalone i18n module — wraps store translations for blueprint pipeline */

#define _POSIX_C_SOURCE 200809L
#include "i18n.h"
#include "import.h"
#include "../../log.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define MAX_TRANSLATION 512
#define I18N_LANG_MAX 6
#define I18N_PACK_LEN 64

struct facade_i18n {
	facade_store_t *store;
	char           *source_lang;
	char           *target_lang;
	/* User pack chain (left → right). npacks==0 → single target_lang. */
	char            packs[I18N_LANG_MAX][I18N_PACK_LEN];
	int             npacks;
	char           *app_name;
	char           *app_identity;
	int             has_count;
	long            count;
	int             zero_is_plural; /* default 1 */
};

/* --- Lifecycle --- */

facade_i18n_t *i18n_create(facade_store_t *store) {
	facade_i18n_t *i = calloc(1, sizeof(*i));
	if (!i) return NULL;
	i->store = store;
	i->source_lang = strdup("en");
	i->target_lang = strdup("en");
	i->zero_is_plural = 1;
	return i;
}

void i18n_free(facade_i18n_t *i18n) {
	if (!i18n) return;
	free(i18n->source_lang);
	free(i18n->target_lang);
	free(i18n->app_name);
	free(i18n->app_identity);
	free(i18n);
}

/* --- Language --- */

void i18n_set_source_lang(facade_i18n_t *i18n, const char *lang) {
	if (!i18n || !lang) return;
	free(i18n->source_lang);
	i18n->source_lang = strdup(lang);
}

/* Pure: split comma chain into packs (trim, skip empties). Returns count. */
static int split_lang_chain(const char *chain, char packs[][I18N_PACK_LEN], int max)
{
	int n = 0;
	const char *p = chain;
	while (p && *p && n < max) {
		while (*p == ',' || *p == ' ' || *p == '\t') p++;
		if (!*p) break;
		const char *s = p;
		while (*p && *p != ',') p++;
		const char *e = p;
		while (e > s && (e[-1] == ' ' || e[-1] == '\t')) e--;
		size_t len = (size_t)(e - s);
		if (len == 0) continue;
		if (len >= I18N_PACK_LEN) len = I18N_PACK_LEN - 1;
		memcpy(packs[n], s, len);
		packs[n][len] = '\0';
		n++;
	}
	return n;
}

void i18n_set_target_lang(facade_i18n_t *i18n, const char *lang) {
	if (!i18n || !lang) return;
	free(i18n->target_lang);
	i18n->target_lang = strdup(lang);
	/* Single pack — clear any prior chain. */
	i18n->npacks = 0;
}

void i18n_set_lang_chain(facade_i18n_t *i18n, const char *chain) {
	if (!i18n || !chain) return;
	i18n->npacks = split_lang_chain(chain, i18n->packs, I18N_LANG_MAX);
	if (i18n->npacks > 0) {
		free(i18n->target_lang);
		i18n->target_lang = strdup(i18n->packs[0]);
	} else {
		i18n_set_target_lang(i18n, "en");
	}
}

void i18n_set_app_name(facade_i18n_t *i18n, const char *name) {
	if (!i18n) return;
	free(i18n->app_name);
	i18n->app_name = name ? strdup(name) : NULL;
}

void i18n_set_app_identity(facade_i18n_t *i18n, const char *identity) {
	if (!i18n) return;
	free(i18n->app_identity);
	i18n->app_identity = identity ? strdup(identity) : NULL;
}

/* --- Plural --- */

void i18n_set_count(facade_i18n_t *i18n, long count) {
	if (!i18n) return;
	i18n->has_count = 1;
	i18n->count = count;
}

void i18n_clear_count(facade_i18n_t *i18n) {
	if (!i18n) return;
	i18n->has_count = 0;
	i18n->count = 0;
}

void i18n_set_zero_is_plural(facade_i18n_t *i18n, int on) {
	if (!i18n) return;
	i18n->zero_is_plural = on ? 1 : 0;
}

int i18n_is_plural(long count, int zero_is_plural) {
	if (count == 1) return 0;
	if (count == 0) return zero_is_plural ? 1 : 0;
	return 1;
}

char *i18n_apply_s(const char *value, int plural) {
	if (!value) return NULL;
	const char *hit = strstr(value, "(s)");
	if (!hit) return NULL;

	size_t pre = (size_t)(hit - value);
	size_t tail = strlen(hit + 3);
	/* singular: drop "(s)"; plural: keep the s only */
	size_t mid = plural ? 1 : 0;
	char *out = malloc(pre + mid + tail + 1);
	if (!out) return NULL;
	memcpy(out, value, pre);
	if (plural) out[pre] = 's';
	memcpy(out + pre + mid, hit + 3, tail + 1);
	return out;
}

const char *i18n_source_lang(const facade_i18n_t *i18n) {
	return i18n ? i18n->source_lang : "en";
}

const char *i18n_target_lang(const facade_i18n_t *i18n) {
	return i18n ? i18n->target_lang : "en";
}

/* --- Translation lookup (TranslationLookupFn compatible) --- */

static char g_translation_buf[MAX_TRANSLATION];

/* Fetch symbol (prefer key+ when plural), then apply (s) if count known.
 * Scope order: app_name (HELLO) → hashed app_identity → global.
 * Apps write packs/prefs under the name they send at admin commands. */
static int lookup_symbol(facade_i18n_t *i18n, const char *sym,
                         const char *tgt, char *out, int out_cap) {
	int plural = i18n->has_count &&
	             i18n_is_plural(i18n->count, i18n->zero_is_plural);
	int found = 0;

	/* Scope keys to try, highest precedence first. */
	const char *scopes[3];
	int nscopes = 0;
	if (i18n->app_name) scopes[nscopes++] = i18n->app_name;
	if (i18n->app_identity) scopes[nscopes++] = i18n->app_identity;

	if (plural) {
		char plus[256];
		int n = snprintf(plus, sizeof(plus), "%s+", sym);
		if (n > 0 && n < (int)sizeof(plus)) {
			for (int i = 0; i < nscopes && !found; i++)
				found = store_i18n_get_scoped(i18n->store, plus, tgt,
				                              scopes[i],
				                              out, out_cap) > 0;
			if (!found)
				found = store_i18n_get(i18n->store, plus, tgt,
				                       out, out_cap) > 0;
		}
	}

	if (!found) {
		for (int i = 0; i < nscopes && !found; i++)
			found = store_i18n_get_scoped(i18n->store, sym, tgt,
			                              scopes[i],
			                              out, out_cap) > 0;
		if (!found)
			found = store_i18n_get(i18n->store, sym, tgt,
			                       out, out_cap) > 0;
	}

	if (found && i18n->has_count) {
		char *applied = i18n_apply_s(out, plural);
		if (applied) {
			strncpy(out, applied, (size_t)out_cap - 1);
			out[out_cap - 1] = '\0';
			free(applied);
		}
	}
	return found;
}

/* One pack: scoped/unscoped symbol, then direct translation pair. */
static int try_pack(facade_i18n_t *i18n, const char *src, const char *pack,
                    const char *string, char *out, int out_cap)
{
	if (lookup_symbol(i18n, string, pack, out, out_cap))
		return 1;
	/* Same language — no cross-lang direct pair; Blueprint map next. */
	if (src && pack && strcmp(src, pack) == 0)
		return 0;
	return store_translation_get(i18n->store, src, pack, string,
	                             out, out_cap) > 0;
}

/* Pure: base language of "en-GB" → "en"; "fr" → "". */
static void lang_base(const char *pack, char *out, size_t cap)
{
	out[0] = '\0';
	if (!pack || !cap) return;
	const char *dash = strchr(pack, '-');
	if (!dash || dash == pack) return;
	size_t n = (size_t)(dash - pack);
	if (n >= cap) n = cap - 1;
	memcpy(out, pack, n);
	out[n] = '\0';
}

const char *i18n_lookup(const char *source_lang, const char *target_lang,
                        const char *string, void *ud) {
	facade_i18n_t *i18n = (facade_i18n_t *)ud;
	if (!i18n || !i18n->store || !string || !string[0])
		return NULL;

	const char *src = source_lang ? source_lang : i18n->source_lang;

	/* Walk: each chain pack (+ base xx), else single target (+ base),
	 * then implicit "en", then source (NULL → Blueprint Translate map). */
	char walk[I18N_LANG_MAX * 2][I18N_PACK_LEN];
	int nwalk = 0;
	if (i18n->npacks > 0) {
		for (int i = 0; i < i18n->npacks && nwalk < I18N_LANG_MAX * 2; i++) {
			snprintf(walk[nwalk++], I18N_PACK_LEN, "%s", i18n->packs[i]);
			char base[I18N_PACK_LEN];
			lang_base(i18n->packs[i], base, sizeof(base));
			if (base[0] && nwalk < I18N_LANG_MAX * 2)
				snprintf(walk[nwalk++], I18N_PACK_LEN, "%s", base);
		}
	} else {
		const char *tgt = target_lang && target_lang[0]
			? target_lang : i18n->target_lang;
		snprintf(walk[nwalk++], I18N_PACK_LEN, "%s", tgt ? tgt : "en");
		char base[I18N_PACK_LEN];
		lang_base(walk[0], base, sizeof(base));
		if (base[0] && nwalk < I18N_LANG_MAX * 2)
			snprintf(walk[nwalk++], I18N_PACK_LEN, "%s", base);
	}

	int tried_en = 0;
	for (int i = 0; i < nwalk; i++) {
		if (strcmp(walk[i], "en") == 0) tried_en = 1;
		if (try_pack(i18n, src, walk[i], string,
		             g_translation_buf, MAX_TRANSLATION))
			return g_translation_buf;
	}
	if (!tried_en &&
	    try_pack(i18n, src, "en", string, g_translation_buf, MAX_TRANSLATION))
		return g_translation_buf;
	return NULL;
}

/* --- Translate a tree --- */

/* @UPPERCASE = var placeholder; @lowercase = translation key (already resolved). */
static int is_upper_token(const char *s, int len) {
	int saw_alpha = 0;
	for (int i = 0; i < len; i++) {
		unsigned char c = (unsigned char)s[i];
		if (c >= 'A' && c <= 'Z') {
			saw_alpha = 1;
		} else if (c >= 'a' && c <= 'z') {
			return 0;
		} else if (!(c >= '0' && c <= '9') && c != '_') {
			return 0;
		}
	}
	return saw_alpha;
}

static int var_name_eq(const char *a, const char *b) {
	if (!a || !b) return 0;
	while (*a && *b) {
		unsigned char ca = (unsigned char)*a++;
		unsigned char cb = (unsigned char)*b++;
		if (ca >= 'A' && ca <= 'Z') ca = (unsigned char)(ca - 'A' + 'a');
		if (cb >= 'A' && cb <= 'Z') cb = (unsigned char)(cb - 'A' + 'a');
		if (ca != cb) return 0;
	}
	return *a == *b;
}

char *i18n_interpolate(const char *template_str,
                       const char **var_names, const char **var_vals,
                       uint32_t var_count) {
	if (!template_str) return NULL;
	if (!strchr(template_str, '@')) return strdup(template_str);

	size_t cap = strlen(template_str) + 1;
	char *buf = malloc(cap);
	if (!buf) return NULL;
	size_t len = 0;

	const char *src = template_str;
	while (*src) {
		if (*src != '@') {
			if (len + 1 >= cap) {
				size_t ncap = cap * 2;
				char *n = realloc(buf, ncap);
				if (!n) { free(buf); return NULL; }
				buf = n;
				cap = ncap;
			}
			buf[len++] = *src++;
			continue;
		}

		const char *tok = src + 1;
		int tlen = 0;
		while (tok[tlen] && (isalnum((unsigned char)tok[tlen]) || tok[tlen] == '_'))
			tlen++;

		const char *rep = NULL;
		if (tlen > 0 && is_upper_token(tok, tlen)) {
			for (uint32_t i = 0; i < var_count; i++) {
				char name[128];
				int nlen = tlen < 127 ? tlen : 127;
				memcpy(name, tok, nlen);
				name[nlen] = '\0';
				if (var_names[i] && var_vals[i] && var_name_eq(var_names[i], name)) {
					rep = var_vals[i];
					break;
				}
			}
		}

		if (rep) {
			size_t rl = strlen(rep);
			while (len + rl + 1 >= cap) {
				size_t ncap = (cap + rl + 1) * 2;
				char *n = realloc(buf, ncap);
				if (!n) { free(buf); return NULL; }
				buf = n;
				cap = ncap;
			}
			memcpy(buf + len, rep, rl);
			len += rl;
			src = tok + tlen;
		} else {
			/* Keep @token as-is (unknown var, or not uppercase) */
			if (len + (size_t)tlen + 2 >= cap) {
				size_t ncap = cap + (size_t)tlen + 2;
				char *n = realloc(buf, ncap);
				if (!n) { free(buf); return NULL; }
				buf = n;
				cap = ncap;
			}
			buf[len++] = '@';
			memcpy(buf + len, tok, tlen);
			len += tlen;
			src = tok + tlen;
		}
	}
	buf[len] = '\0';
	return buf;
}

/* --- Var defaults → seed map --- */

typedef struct {
	char **names;
	char **vals;
	uint32_t count;
	uint32_t cap;
} VarMap;

static void varmap_init(VarMap *m) {
	m->names = NULL;
	m->vals = NULL;
	m->count = 0;
	m->cap = 0;
}

static void varmap_add(VarMap *m, const char *name, const char *val) {
	if (!name || !name[0] || !val) return;
	if (m->count >= m->cap) {
		uint32_t cap = m->cap ? m->cap * 2 : 8;
		char **nn = realloc(m->names, cap * sizeof(char *));
		char **vv = realloc(m->vals, cap * sizeof(char *));
		if (!nn || !vv) { free(nn); free(vv); return; }
		m->names = nn;
		m->vals = vv;
		m->cap = cap;
	}
	m->names[m->count] = strdup(name);
	m->vals[m->count] = strdup(val);
	m->count++;
}

static void varmap_free(VarMap *m) {
	for (uint32_t i = 0; i < m->count; i++) {
		free(m->names[i]);
		free(m->vals[i]);
	}
	free(m->names);
	free(m->vals);
}

static void binding_default_str(const FacadeValue *v, char *out, size_t out_cap) {
	out[0] = '\0';
	if (!v->as.binding.has_default) return;
	switch (v->as.binding.default_type) {
	case FACADE_VAL_STRING:
		if (v->as.binding.default_val.s)
			snprintf(out, out_cap, "%s", v->as.binding.default_val.s);
		break;
	case FACADE_VAL_INT:
		snprintf(out, out_cap, "%lld", (long long)v->as.binding.default_val.i);
		break;
	case FACADE_VAL_FLOAT:
		snprintf(out, out_cap, "%g", v->as.binding.default_val.f);
		break;
	case FACADE_VAL_BOOL:
		snprintf(out, out_cap, "%u", v->as.binding.default_val.b ? 1u : 0u);
		break;
	default:
		break;
	}
}

/* Defaults live either on FACADE_VAL_BINDING values, or as sibling
 * bind/default props on a Var[] child widget. */
static void collect_var_defaults(const FacadeTree *tree, VarMap *m) {
	for (uint32_t i = 0; i < tree->prop_count; i++) {
		const FacadeProperty *p = &tree->props[i];
		if (p->val.type != FACADE_VAL_BINDING) continue;
		char buf[256];
		binding_default_str(&p->val, buf, sizeof(buf));
		if (buf[0])
			varmap_add(m, p->val.as.binding.var_name, buf);
	}

	for (uint32_t n = 0; n < tree->node_count; n++) {
		if (tree->nodes[n].opcode != WIDGET_VAR) continue;
		const char *bind_name = NULL;
		const char *def_val = NULL;
		for (uint32_t i = 0; i < tree->prop_count; i++) {
			const FacadeProperty *p = &tree->props[i];
			if (p->node_idx != n) continue;
			if (p->opcode == PROP_BIND && p->val.type == FACADE_VAL_BINDING)
				bind_name = p->val.as.binding.var_name;
			else if (p->opcode == PROP_DEFAULT && p->val.type == FACADE_VAL_STRING)
				def_val = p->val.as.s;
		}
		if (bind_name && def_val)
			varmap_add(m, bind_name, def_val);
	}
}

static int string_has_upper_at(const char *s) {
	if (!s || !strchr(s, '@')) return 0;
	const char *p = s;
	while ((p = strchr(p, '@')) != NULL) {
		const char *tok = p + 1;
		int tlen = 0;
		while (tok[tlen] && (isalnum((unsigned char)tok[tlen]) || tok[tlen] == '_'))
			tlen++;
		if (tlen > 0 && is_upper_token(tok, tlen))
			return 1;
		p = tok + tlen;
	}
	return 0;
}

static void interpolate_tree_defaults(FacadeTree *tree, uint32_t node_idx,
                                      const VarMap *m) {
	if (m->count == 0) return;
	FacadeNode *node = &tree->nodes[node_idx];

	if (node->opcode != WIDGET_TRANSLATE) {
		for (uint32_t i = 0; i < tree->prop_count; i++) {
			FacadeProperty *p = &tree->props[i];
			if (p->node_idx != node_idx || p->val.type != FACADE_VAL_STRING ||
			    !p->val.as.s)
				continue;
			if (!string_has_upper_at(p->val.as.s))
				continue;
			char **names = m->names;
			char **vals = m->vals;
			char *out = i18n_interpolate(p->val.as.s,
			                             (const char **)names,
			                             (const char **)vals,
			                             m->count);
			if (out) {
				free(p->val.as.s);
				p->val.as.s = out;
			}
		}
	}

	for (uint32_t i = 0; i < node->child_count; i++)
		interpolate_tree_defaults(tree, tree->children[node->child_start + i], m);
}

int i18n_translate_tree(facade_i18n_t *i18n, FacadeTree *tree) {
	if (!tree) return -1;

	const char *src_lang = i18n ? i18n->source_lang : "en";
	const char *tgt_lang = i18n ? i18n->target_lang : "en";

	/* Collect Var defaults first so count can drive plural pick in lookup. */
	VarMap vars;
	varmap_init(&vars);
	collect_var_defaults(tree, &vars);

	int auto_count = 0;
	if (i18n && !i18n->has_count) {
		for (uint32_t i = 0; i < vars.count; i++) {
			if (var_name_eq(vars.names[i], "count")) {
				i18n_set_count(i18n, strtol(vars.vals[i], NULL, 10));
				auto_count = 1;
				break;
			}
		}
	}

	/* Always run: same-lang resolves DB overrides then Blueprint source;
	 * cross-lang resolves target then falls back to Blueprint. */
	TranslationLookupFn fn = i18n ? i18n_lookup : NULL;

	FacadeTree *result = facade_translate(tree, src_lang, tgt_lang, fn, i18n);
	(void)result;

	/* Seed @UPPERCASE from Var defaults; face re-interpolates at runtime. */
	interpolate_tree_defaults(tree, tree->root_idx, &vars);
	varmap_free(&vars);

	/* Don't leak auto-derived count into a later tree on the same i18n. */
	if (auto_count)
		i18n_clear_count(i18n);
	return 0;
}

/* --- Translate a single string --- */

const char *i18n_translate(facade_i18n_t *i18n, const char *src) {
	if (!i18n || !src || !src[0]) return src;
	return i18n_lookup(i18n->source_lang, i18n->target_lang, src, i18n);
}

/* --- Import pipeline --- */

static int file_exists(const char *path) {
	struct stat st;
	return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

int i18n_import_app_sources(facade_store_t *store, const char *blueprint_dir,
                            const char *app_identity,
                            const char *global_i18n_dir,
                            const char *target_lang) {
	if (!store || !app_identity) return -1;
	if (!target_lang || !target_lang[0]) target_lang = "en";

	int total = 0;
	char path[1024];
	char home[1024];

	/* One transaction for the whole import (handoff issue 9). Each
	 * store_i18n_add_scoped is an auto-commit INSERT; under WAL+FULL
	 * that is an fsync per row (~10ms × 750 ≈ 5.5s per language flip).
	 * Batched: one commit for the run — and the import becomes
	 * all-or-nothing instead of leaving partial rows on failure. */
	store_exec(store_db(store), "BEGIN IMMEDIATE");

	/* 1. App source packs: apps/{identity}/i18n/{lang}.i18n (level 0).
	 * import_dir skips app.i18n and my_very_own.i18n. */
	snprintf(path, sizeof(path), "%s/%s/i18n",
	         blueprint_dir ? blueprint_dir : "", app_identity);
	int n = i18n_import_dir(store, path, app_identity, 0);
	if (n > 0) total += n;
	log_info("i18n: imported app packs for %s from %s: %d entries",
	         app_identity, path, n);

	/* 2. App personal: apps/{identity}/i18n/my_very_own.i18n (level 2)
	 *    under active target language — not lang "my_very_own". */
	snprintf(path, sizeof(path), "%s/%s/i18n/my_very_own.i18n",
	         blueprint_dir ? blueprint_dir : "", app_identity);
	if (file_exists(path)) {
		n = i18n_import_file_scoped(store, path, target_lang, app_identity, 2);
		if (n > 0) total += n;
		log_info("i18n: imported app my_very_own for %s as %s: %d entries",
		         app_identity, target_lang, n);
	}

	/* 3. Global personal: {facade_home}/my_very_own.i18n (level 1).
	 *    facade_home = parent of blueprint_dir (~/.facade/apps → ~/.facade). */
	if (blueprint_dir && blueprint_dir[0]) {
		snprintf(home, sizeof(home), "%s/..", blueprint_dir);
		snprintf(path, sizeof(path), "%s/my_very_own.i18n", home);
		if (file_exists(path)) {
			n = i18n_import_file_scoped(store, path, target_lang, app_identity, 1);
			if (n > 0) total += n;
			log_info("i18n: imported global my_very_own as %s: %d entries",
			         target_lang, n);
		}
	}

	/* Legacy pack-dir layout: {global_i18n_dir}/my_very_own.i18n */
	if (global_i18n_dir && global_i18n_dir[0]) {
		snprintf(path, sizeof(path), "%s/my_very_own.i18n", global_i18n_dir);
		if (file_exists(path)) {
			n = i18n_import_file_scoped(store, path, target_lang, app_identity, 1);
			if (n > 0) total += n;
			log_info("i18n: imported pack-dir my_very_own as %s: %d entries",
			         target_lang, n);
		}
	}

	store_exec(store_db(store), "COMMIT");

	log_info("i18n: total imported %d entries for %s (target=%s)",
	         total, app_identity, target_lang);
	return total;
}
