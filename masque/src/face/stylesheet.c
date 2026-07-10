/* stylesheet.c */
/* Default masque-kv stylesheet parser for facades */

#define _POSIX_C_SOURCE 200809L
#include "face.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>

struct masque_stylesheet {
	char font[256];
	int  font_size;
};

masque_stylesheet_t *masque_stylesheet_alloc(void) {
	masque_stylesheet_t *s = calloc(1, sizeof(*s));
	if (s) s->font_size = 14;
	return s;
}

void masque_stylesheet_free(masque_stylesheet_t *s) {
	free(s);
}

static char *kv_trim(char *s) {
	while (*s && isspace((unsigned char)*s)) s++;
	char *end = s + strlen(s);
	while (end > s && isspace((unsigned char)end[-1])) end--;
	*end = '\0';
	return s;
}

int masque_parse_stylesheet(const char *text, masque_stylesheet_t *out) {
	if (!text || !out) return -1;
	memset(out, 0, sizeof(*out));
	out->font_size = 14;

	char *buf = strdup(text);
	if (!buf) return -1;

	char *line = strtok(buf, "\n");
	while (line) {
		char *s = kv_trim(line);
		if (*s == '\0' || *s == '#') { line = strtok(NULL, "\n"); continue; }

		char *eq = strchr(s, '=');
		if (!eq) { line = strtok(NULL, "\n"); continue; }

		*eq = '\0';
		char *key = kv_trim(s);
		char *val = kv_trim(eq + 1);

		if (strcmp(key, "font") == 0) {
			strncpy(out->font, val, sizeof(out->font) - 1);
		} else if (strcmp(key, "font_size") == 0) {
			out->font_size = atoi(val);
		}

		line = strtok(NULL, "\n");
	}

	free(buf);
	return 0;
}

int masque_stylesheet_has_font(const masque_stylesheet_t *s) {
	return s && s->font[0] != '\0';
}

const char *masque_stylesheet_font(const masque_stylesheet_t *s) {
	return s ? s->font : NULL;
}

int masque_stylesheet_font_size(const masque_stylesheet_t *s) {
	return s ? s->font_size : 14;
}
