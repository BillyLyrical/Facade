/* style.c — pewter: tiny CSS-like stylesheet → newt coloursets
 *
 * Deliberately not a real CSS engine. Text file constraint from
 * writing_facades.md; the dialect is pewter's own (colour names only).
 */

#include "style.h"
#include <facade/log.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <newt.h>

static void trim(char *s)
{
	char *p = s;
	while (*p && isspace((unsigned char)*p)) p++;
	if (p != s) memmove(s, p, strlen(p) + 1);
	size_t n = strlen(s);
	while (n && isspace((unsigned char)s[n - 1]))
		s[--n] = '\0';
}

/* ── colourset → names → RGB (for PNG raster) ──
 * newtSetColor stores names we chose. Keep the last names per
 * colourset so capture can map cell.color → RGB without guessing
 * slang's opaque palette. Index covers builtins (2..24) + CUSTOM. */
#define PEW_CS_SLOTS 64
static char g_cs_fg[PEW_CS_SLOTS][24];
static char g_cs_bg[PEW_CS_SLOTS][24];
static int  g_cs_set[PEW_CS_SLOTS];

static int cs_slot(int cs)
{
	if (cs < 0 || cs >= PEW_CS_SLOTS)
		return -1;
	return cs;
}

/* xterm 16-colour defaults — what TUI screenshots usually mean. */
static uint32_t name_to_rgb(const char *name, uint32_t def)
{
	if (!name || !*name)
		return def;
	/* #rrggbb */
	if (name[0] == '#') {
		unsigned r = 0, g = 0, b = 0;
		if (sscanf(name + 1, "%02x%02x%02x", &r, &g, &b) == 3)
			return ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
		return def;
	}
	/* "bright cyan" / "bright-cyan" / "cyan" */
	int bright = 0;
	const char *base = name;
	if (strncmp(name, "bright ", 7) == 0) {
		bright = 1;
		base = name + 7;
	} else if (strncmp(name, "bright-", 7) == 0) {
		bright = 1;
		base = name + 7;
	}
	static const struct { const char *n; uint32_t c; } tab[] = {
		{ "black",   0x000000 }, { "red",     0xCD0000 },
		{ "green",   0x00CD00 }, { "yellow",  0xCDCD00 },
		{ "blue",    0x0000EE }, { "magenta", 0xCD00CD },
		{ "cyan",    0x00CDCD }, { "white",   0xE5E5E5 },
		{ "gray",    0x7F7F7F }, { "grey",    0x7F7F7F },
	};
	static const uint32_t bright_tab[8] = {
		0x7F7F7F, 0xFF0000, 0x00FF00, 0xFFFF00,
		0x5C5CFF, 0xFF00FF, 0x00FFFF, 0xFFFFFF,
	};
	for (size_t i = 0; i < sizeof tab / sizeof tab[0]; i++) {
		if (strcmp(base, tab[i].n) == 0) {
			if (bright && i < 8)
				return bright_tab[i];
			return tab[i].c;
		}
	}
	/* bright-white style aliases */
	if (bright && strcmp(base, "white") == 0)
		return 0xFFFFFF;
	return def;
}

static void cs_record(int cs, const char *fg, const char *bg)
{
	int i = cs_slot(cs);
	if (i < 0)
		return;
	if (fg)
		snprintf(g_cs_fg[i], sizeof g_cs_fg[i], "%s", fg);
	if (bg)
		snprintf(g_cs_bg[i], sizeof g_cs_bg[i], "%s", bg);
	g_cs_set[i] = 1;
}

int pew_colorset_rgb(int cs, uint32_t *fg, uint32_t *bg)
{
	int i = cs_slot(cs);
	const char *fn = (i >= 0 && g_cs_set[i]) ? g_cs_fg[i] : "white";
	const char *bn = (i >= 0 && g_cs_set[i]) ? g_cs_bg[i] : "black";
	/* Unset slot names may be empty strings — treat as default. */
	if (fg)
		*fg = name_to_rgb(fn[0] ? fn : "white", 0xE5E5E5);
	if (bg)
		*bg = name_to_rgb(bn[0] ? bn : "black", 0x000000);
	return 0;
}

static int parse_color(const char *in, char *out, size_t outsz)
{
	/* Accept: white, black, red, …, gray, bright-cyan, bright cyan, #rrggbb */
	char buf[24];
	snprintf(buf, sizeof buf, "%s", in);
	trim(buf);
	for (char *p = buf; *p; p++)
		*p = (char)tolower((unsigned char)*p);
	/* newt wants "bright cyan" (space) in some builds; store both-safe form */
	if (strncmp(buf, "bright-", 7) == 0) {
		char tmp[24];
		snprintf(tmp, sizeof tmp, "bright %s", buf + 7);
		snprintf(buf, sizeof buf, "%s", tmp);
	}
	snprintf(out, outsz, "%s", buf);
	return 1;
}

static void rule_set_prop(PewStyleRule *r, const char *key, const char *val)
{
	if (strcmp(key, "fg") == 0 || strcmp(key, "color") == 0 ||
	    strcmp(key, "foreground") == 0) {
		if (parse_color(val, r->fg, sizeof r->fg))
			r->has_fg = 1;
	} else if (strcmp(key, "bg") == 0 || strcmp(key, "background") == 0 ||
	           strcmp(key, "background-color") == 0) {
		if (parse_color(val, r->bg, sizeof r->bg))
			r->has_bg = 1;
	} else if (strcmp(key, "bold") == 0) {
		r->bold = (strcmp(val, "1") == 0 || strcmp(val, "true") == 0 ||
		           *val == '\0' || strcmp(val, "bold") == 0);
	} else if (strcmp(key, "dim") == 0 || strcmp(key, "muted") == 0) {
		r->dim = (strcmp(val, "1") == 0 || strcmp(val, "true") == 0 ||
		          *val == '\0' || strcmp(val, "dim") == 0);
	}
}

void pew_style_parse(PewStyle *st, const char *content, size_t len)
{
	memset(st, 0, sizeof *st);
	if (!content || !len)
		return;

	char *buf = malloc(len + 1);
	if (!buf) return;
	memcpy(buf, content, len);
	buf[len] = '\0';

	/* Strip comments */
	for (char *p = buf; *p; p++) {
		if (p[0] == '/' && p[1] == '*') {
			char *end = strstr(p + 2, "*/");
			if (!end) { *p = '\0'; break; }
			memset(p, ' ', (size_t)(end + 2 - p));
			p = end + 1;
		}
	}

	char *save = NULL;
	for (char *line = strtok_r(buf, "\n", &save); line;
	     line = strtok_r(NULL, "\n", &save)) {
		trim(line);
		if (!*line || *line == '#')
			continue;

		/* Split selector { body } across lines is rare; keep simple:
		 * "Sel { k: v; k: v }" on one line, or "Sel {" then body lines. */
		char *brace = strchr(line, '{');
		PewStyleRule *r = NULL;
		if (brace) {
			if (st->count >= PEW_STYLE_MAX_RULES)
				continue;
			r = &st->rules[st->count++];
			memset(r, 0, sizeof *r);
			*brace = '\0';
			trim(line);
			snprintf(r->selector, sizeof r->selector, "%s", line);
			line = brace + 1;
		} else if (st->count > 0 && strchr(line, ':')) {
			r = &st->rules[st->count - 1];
		} else {
			continue;
		}

		/* declarations in `line`, ending at } */
		char *body = line;
		char *close = strchr(body, '}');
		if (close) *close = '\0';

		char *dsave = NULL;
		for (char *d = strtok_r(body, ";", &dsave); d;
		     d = strtok_r(NULL, ";", &dsave)) {
			trim(d);
			if (!*d) continue;
			char *colon = strchr(d, ':');
			if (colon) {
				*colon = '\0';
				trim(d);
				trim(colon + 1);
				rule_set_prop(r, d, colon + 1);
			} else {
				/* bare flags: bold / dim / underline */
				rule_set_prop(r, d, "");
			}
		}
	}

	log_info("pewter: parsed %d style rule(s)", st->count);
	free(buf);
}

/* ── selector → newt coloursets ── */

static int sel_is(const char *sel, const char *base, const char *pseudo)
{
	/* "Button:active" vs base "Button" + pseudo "active".
	 * Pseudo NULL = no pseudo accepted. */
	char name[64];
	snprintf(name, sizeof name, "%s", sel);
	char *colon = strchr(name, ':');
	if (colon) {
		*colon = '\0';
		if (strcasecmp(name, base) != 0)
			return 0;
		return pseudo && strcasecmp(colon + 1, pseudo) == 0;
	}
	/* bare selector also paints the :active twin */
	return strcasecmp(name, base) == 0;
}

static void apply_one(const PewStyleRule *r, int cs)
{
	if (r->has_fg || r->has_bg) {
		/* newtSetColor takes char* (historical, not written through) */
		char *fg = (char *)(r->has_fg ? r->fg : "default");
		char *bg = (char *)(r->has_bg ? r->bg : "default");
		newtSetColor(cs, fg, bg);
		cs_record(cs, r->has_fg ? r->fg : NULL, r->has_bg ? r->bg : NULL);
	}
	/* bold/dim have no newt attribute API — colour only. */
	if (r->bold || r->dim)
		log_debug("pewter: rule '%s' bold=%d dim=%d (colour-only TUI)",
		          r->selector, r->bold, r->dim);
}

void pew_style_apply(const PewStyle *st)
{
	if (!st) return;
	for (int i = 0; i < st->count; i++) {
		const PewStyleRule *r = &st->rules[i];
		const char *s = r->selector;

		if (strcasecmp(s, ":root") == 0 || strcasecmp(s, "root") == 0 ||
		    strcasecmp(s, "Window") == 0) {
			apply_one(r, NEWT_COLORSET_ROOT);
			apply_one(r, NEWT_COLORSET_ROOTTEXT);
			apply_one(r, NEWT_COLORSET_HELPLINE);
			apply_one(r, NEWT_COLORSET_WINDOW);
			apply_one(r, NEWT_COLORSET_BORDER);
		} else if (sel_is(s, "Title", NULL) || sel_is(s, "Tab", NULL)) {
			apply_one(r, NEWT_COLORSET_TITLE);
		} else if (sel_is(s, "Label", NULL)) {
			apply_one(r, NEWT_COLORSET_LABEL);
		} else if (sel_is(s, "Button", NULL)) {
			apply_one(r, NEWT_COLORSET_BUTTON);
			apply_one(r, NEWT_COLORSET_COMPACTBUTTON);
		} else if (sel_is(s, "Button", "active") ||
		           sel_is(s, "Button", "focus")) {
			apply_one(r, NEWT_COLORSET_ACTBUTTON);
		} else if (sel_is(s, "Checkbox", NULL) ||
		           sel_is(s, "Radio", NULL)) {
			apply_one(r, NEWT_COLORSET_CHECKBOX);
		} else if (sel_is(s, "Checkbox", "active") ||
		           sel_is(s, "Radio", "active")) {
			apply_one(r, NEWT_COLORSET_ACTCHECKBOX);
		} else if (sel_is(s, "Entry", NULL) ||
		           sel_is(s, "Stepper", NULL)) {
			apply_one(r, NEWT_COLORSET_ENTRY);
		} else if (sel_is(s, "Entry", "focus") ||
		           sel_is(s, "Entry", "active") ||
		           sel_is(s, "Stepper", "active")) {
			/* newt 0.52 has no ACTENTRY colourset — focus shares ENTRY. */
			apply_one(r, NEWT_COLORSET_ENTRY);
		} else if (sel_is(s, "Entry", "disabled")) {
			apply_one(r, NEWT_COLORSET_DISENTRY);
		} else if (sel_is(s, "Listbox", NULL) ||
		           sel_is(s, "Combobox", NULL)) {
			apply_one(r, NEWT_COLORSET_LISTBOX);
			apply_one(r, NEWT_COLORSET_SELLISTBOX);
		} else if (sel_is(s, "Listbox", "active") ||
		           sel_is(s, "Listbox", "selected") ||
		           sel_is(s, "Combobox", "active")) {
			apply_one(r, NEWT_COLORSET_ACTLISTBOX);
			apply_one(r, NEWT_COLORSET_ACTSELLISTBOX);
		} else if (sel_is(s, "TextArea", NULL) ||
		           sel_is(s, "Markdown", NULL)) {
			apply_one(r, NEWT_COLORSET_TEXTBOX);
		} else if (sel_is(s, "TextArea", "active") ||
		           sel_is(s, "Markdown", "active")) {
			apply_one(r, NEWT_COLORSET_ACTTEXTBOX);
		} else if (sel_is(s, "Slider", NULL) ||
		           sel_is(s, "ProgressBar", NULL)) {
			apply_one(r, NEWT_COLORSET_EMPTYSCALE);
			apply_one(r, NEWT_COLORSET_FULLSCALE);
		} else if (sel_is(s, "StatusBar", NULL)) {
			apply_one(r, NEWT_COLORSET_HELPLINE);
			apply_one(r, NEWT_COLORSET_ROOTTEXT);
		} else {
			log_debug("pewter: unmatched style selector '%s'", s);
		}
	}
	newtRefresh();
}

/* FACADE_KV is a key/value text file (trinket/veneer). Only root colours
 * matter in a TUI — font/zoom do not. */
void pew_style_apply_kv(const char *content, size_t len)
{
	if (!content || !len) return;
	PewStyle st;
	pew_style_parse(&st, content, len);
	/* Treat every rule as root-ish if the file has no CSS braces. */
	for (int i = 0; i < st.count; i++) {
		if (st.rules[i].has_fg || st.rules[i].has_bg) {
			if (st.rules[i].has_fg)
				newtSetColor(NEWT_COLORSET_ROOT, st.rules[i].fg,
				             (char *)"default");
			if (st.rules[i].has_bg)
				newtSetColor(NEWT_COLORSET_ROOT, (char *)"default",
				             st.rules[i].bg);
		}
	}
}
