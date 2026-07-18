/* scanner.c */
/* Low-level character scanner with line/col tracking */
/* #include'd into parser.c — not a separate compilation unit */

#include <ctype.h>

typedef struct {
	const char *source;
	int pos;
	int line;
	int col;
} Scanner;

static Scanner scanner_init(const char *source) {
	Scanner s;
	s.source = source;
	s.pos = 0;
	s.line = 1;
	s.col = 1;
	return s;
}

static char scanner_peek(const Scanner *s) {
	return s->source[s->pos];
}

static char scanner_advance(Scanner *s) {
	char c = s->source[s->pos++];
	if (c == '\n') {
		s->line++;
		s->col = 1;
	} else if (c != '\0') {
		s->col++;
	}
	return c;
}

static void scanner_skip_ws(Scanner *s) {
	for (;;) {
		while (scanner_peek(s) != '\0' && isspace((unsigned char)scanner_peek(s)))
			scanner_advance(s);
		if (scanner_peek(s) == '#') {
			while (scanner_peek(s) != '\0' && scanner_peek(s) != '\n')
				scanner_advance(s);
			continue;
		}
		break;
	}
}
