/* markdown.c — cmark-gfm → Tk `text` tags (offset-based, no Gtk marks)
 *
 * A mark is just the char offset at insert time. The walk renders into a
 * plain C string and records {start,end,tag} ranges; one Tcl script does
 * the insert plus every `tag add`. No left-gravity trap (veneer lesson).
 *
 * Tables are box-drawn monospace: column widths come from a plain-text
 * pass over each cell, measured in UTF-8 characters.
 */

#include "trinket.h"
#include <facade/log.h>
#include <cmark-gfm.h>
#include <cmark-gfm-core-extensions.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
	size_t start, end;   /* char offsets into the rendered text */
	const char *tag;
} MdRange;

typedef struct {
	TrinkSb text;
	size_t chars;        /* char offset corresponding to text.len */
	MdRange *ranges;
	size_t nr, capr;
} MdOut;

static void md_puts(MdOut *o, const char *s, size_t n) {
	if (!n) return;
	trinket_sb_appendn(&o->text, s, n);
	for (size_t i = 0; i < n; i++)
		if ((s[i] & 0xC0) != 0x80) o->chars++;
}

static void md_putsz(MdOut *o, const char *s) { md_puts(o, s, strlen(s)); }

static size_t md_mark(MdOut *o) { return o->chars; }

static void md_span(MdOut *o, size_t start, const char *tag) {
	if (o->chars <= start) return;
	if (o->nr >= o->capr) {
		size_t cap = o->capr ? o->capr * 2 : 32;
		MdRange *r = realloc(o->ranges, cap * sizeof *r);
		if (!r) return;
		o->ranges = r;
		o->capr = cap;
	}
	o->ranges[o->nr].start = start;
	o->ranges[o->nr].end = o->chars;
	o->ranges[o->nr].tag = tag;
	o->nr++;
}

/* ── cmark helpers ── */

/* Extension nodes (table/strikethrough) have dynamic type ids; the type
 * string is the stable public name. */
static int md_node_is(cmark_node *n, const char *name) {
	const char *ts = cmark_node_get_type_string(n);
	return ts && strcmp(ts, name) == 0;
}

/* Plain text of a subtree — width measurement only. */
static size_t md_plain_len(cmark_node *n) {
	size_t chars = 0;
	for (; n; n = cmark_node_next(n)) {
		cmark_node_type t = cmark_node_get_type(n);
		if (t == CMARK_NODE_TEXT || t == CMARK_NODE_CODE) {
			const char *lit = cmark_node_get_literal(n);
			if (lit) {
				for (const unsigned char *p = (const unsigned char *)lit; *p; p++)
					if ((*p & 0xC0) != 0x80) chars++;
			}
		} else if (t == CMARK_NODE_SOFTBREAK || t == CMARK_NODE_LINEBREAK) {
			chars++;
		}
		chars += md_plain_len(cmark_node_first_child(n));
	}
	return chars;
}

static void md_blank_line_above(MdOut *o) {
	if (o->chars == 0) return;
	if (o->text.len > 0 && o->text.buf[o->text.len - 1] == '\n') {
		if (o->text.len >= 2 && o->text.buf[o->text.len - 2] == '\n')
			return;
		md_putsz(o, "\n");
		return;
	}
	md_putsz(o, "\n\n");
}

/* Alignment bits from cmark-gfm's table.c — not in the public headers. */
#define MD_TABLE_ALIGN_LEFT   1
#define MD_TABLE_ALIGN_RIGHT  2
#define MD_TABLE_ALIGN_CENTER 4

static void md_border(MdOut *o, const size_t *w, int ncols,
                      const char *left, const char *mid, const char *right) {
	md_putsz(o, left);
	for (int i = 0; i < ncols; i++) {
		if (i) md_putsz(o, mid);
		for (size_t j = 0; j < w[i] + 2; j++) md_putsz(o, "─");
	}
	md_putsz(o, right);
	md_putsz(o, "\n");
}

static cmark_node *md_next_cell(cmark_node *cell) {
	cell = cell ? cmark_node_next(cell) : NULL;
	while (cell && !md_node_is(cell, "table_cell"))
		cell = cmark_node_next(cell);
	return cell;
}

/* Walk one table subtree in two passes: measure, then box-draw. */
static void md_table(MdOut *o, cmark_node *table) {
	uint16_t ncols = cmark_gfm_extensions_get_table_columns(table);
	if (!ncols) return;
	uint8_t *aligns = cmark_gfm_extensions_get_table_alignments(table);

	size_t w[64];
	if (ncols > 64) ncols = 64;
	for (int i = 0; i < ncols; i++) w[i] = 0;

	int nrows = 0;
	for (cmark_node *row = cmark_node_first_child(table); row;
	     row = cmark_node_next(row)) {
		if (!md_node_is(row, "table_row") && !md_node_is(row, "table_header"))
			continue;
		cmark_node *cell = cmark_node_first_child(row);
		while (cell && !md_node_is(cell, "table_cell"))
			cell = cmark_node_next(cell);
		for (int col = 0; col < (int)ncols && cell; col++, cell = md_next_cell(cell)) {
			size_t len = md_plain_len(cmark_node_first_child(cell));
			if (len > w[col]) w[col] = len;
		}
		nrows++;
	}
	if (nrows == 0) return;

	md_blank_line_above(o);
	size_t tstart = md_mark(o);

	md_border(o, w, ncols, "┌", "┬", "┐");
	for (cmark_node *row = cmark_node_first_child(table); row;
	     row = cmark_node_next(row)) {
		if (!md_node_is(row, "table_row") && !md_node_is(row, "table_header"))
			continue;
		int is_hdr = cmark_gfm_extensions_get_table_row_is_header(row) != 0;
		size_t rstart = md_mark(o);

		cmark_node *cell = cmark_node_first_child(row);
		while (cell && !md_node_is(cell, "table_cell"))
			cell = cmark_node_next(cell);
		for (int col = 0; col < (int)ncols; col++, cell = md_next_cell(cell)) {
			md_putsz(o, col == 0 ? "│ " : " │ ");
			size_t len = cell ? md_plain_len(cmark_node_first_child(cell)) : 0;
			size_t room = w[col] > len ? w[col] - len : 0;
			uint8_t al = aligns ? aligns[col] : MD_TABLE_ALIGN_LEFT;
			size_t lpad = 0;
			if (al & MD_TABLE_ALIGN_RIGHT) lpad = room;
			else if (al & MD_TABLE_ALIGN_CENTER) lpad = room / 2;
			size_t rpad = room - lpad;

			/* Cell text goes through the normal inline walk so nested
			 * emphasis keeps its tags; the padding is plain. */
			size_t inner = md_mark(o);
			(void)inner;
			for (size_t i = 0; i < lpad; i++) md_putsz(o, " ");
			if (cell) {
				cmark_node *first = cmark_node_first_child(cell);
				/* Inline walk without block spacing. */
				cmark_iter *it = first ? cmark_iter_new(first) : NULL;
				if (it) {
					cmark_event_type ev;
					while ((ev = cmark_iter_next(it)) != CMARK_EVENT_DONE) {
						cmark_node *n = cmark_iter_get_node(it);
						cmark_node_type t = cmark_node_get_type(n);
						if (ev == CMARK_EVENT_ENTER) {
							if (t == CMARK_NODE_TEXT) {
								const char *lit = cmark_node_get_literal(n);
								if (lit) md_putsz(o, lit);
							} else if (t == CMARK_NODE_SOFTBREAK ||
							           t == CMARK_NODE_LINEBREAK) {
								md_putsz(o, " ");
							} else if (t == CMARK_NODE_CODE) {
								size_t m = md_mark(o);
								const char *lit = cmark_node_get_literal(n);
								if (lit) md_putsz(o, lit);
								md_span(o, m, "code");
							}
						}
					}
					cmark_iter_free(it);
				}
			}
			for (size_t i = 0; i < rpad; i++) md_putsz(o, " ");
		}
		md_putsz(o, " │\n");
		if (is_hdr) md_span(o, rstart, "bold");
	}
	md_border(o, w, ncols, "└", "┴", "┘");
	md_blank_line_above(o);
	md_span(o, tstart, "monospace");
}

/* ── main walk ── */

static void md_walk(MdOut *o, cmark_node *doc) {
	cmark_iter *iter = cmark_iter_new(doc);
	cmark_event_type ev;
	cmark_node *node;
	/* Style stack of (start, tag) opened at ENTER, closed at EXIT. */
	enum { MD_MAX_MARKS = 64 };
	size_t starts[MD_MAX_MARKS];
	const char *tags[MD_MAX_MARKS];
	int sp = 0;
	cmark_node *skip = NULL; /* table subtree rendered whole, then skipped */

	while ((ev = cmark_iter_next(iter)) != CMARK_EVENT_DONE) {
		node = cmark_iter_get_node(iter);
		cmark_node_type ntype = cmark_node_get_type(node);

		if (skip) {
			if (ev == CMARK_EVENT_EXIT && node == skip) skip = NULL;
			continue;
		}

		if (ev == CMARK_EVENT_ENTER) {
			const char *tag = NULL;
			switch (ntype) {
			case CMARK_NODE_TEXT: {
				const char *lit = cmark_node_get_literal(node);
				if (lit) md_putsz(o, lit);
				break;
			}
			case CMARK_NODE_SOFTBREAK:
				md_putsz(o, " ");
				break;
			case CMARK_NODE_LINEBREAK:
				md_putsz(o, "\n");
				break;
			case CMARK_NODE_CODE:
				/* Literal lives on the node — mark, then insert. */
				tag = "code";
				goto push_then_literal;
			case CMARK_NODE_STRONG: tag = "bold"; break;
			case CMARK_NODE_EMPH:  tag = "italic"; break;
			case CMARK_NODE_LINK:
			case CMARK_NODE_IMAGE: tag = "link"; break;
			case CMARK_NODE_HEADING: {
				md_blank_line_above(o);
				int level = cmark_node_get_heading_level(node);
				static const char *htags[7] = {
					NULL, "heading1", "heading2", "heading3",
					"heading4", "heading5", "heading6"
				};
				tag = (level >= 1 && level <= 6) ? htags[level] : NULL;
				break;
			}
			case CMARK_NODE_CODE_BLOCK: {
				tag = "codeblock";
push_then_literal:
				if (tag && sp < MD_MAX_MARKS) {
					starts[sp] = md_mark(o);
					tags[sp] = tag;
					sp++;
					tag = NULL;
				}
				const char *lit = cmark_node_get_literal(node);
				if (lit) md_putsz(o, lit);
				break;
			}
			case CMARK_NODE_BLOCK_QUOTE:
				tag = "blockquote";
				break;
			case CMARK_NODE_ITEM: {
				/* Bullet/number here; the item's paragraph EXIT supplies
				 * the newline (ITEM no longer does — that double-spaced). */
				cmark_node *list = cmark_node_parent(node);
				int depth = 0;
				for (cmark_node *a = list; a; a = cmark_node_parent(a))
					if (cmark_node_get_type(a) == CMARK_NODE_LIST) depth++;
				int indent = depth > 0 ? (depth - 1) * 2 : 0;
				char prefix[48];
				if (list && cmark_node_get_list_type(list) == CMARK_ORDERED_LIST) {
					int n = cmark_node_get_list_start(list);
					for (cmark_node *s = cmark_node_previous(node); s;
					     s = cmark_node_previous(s))
						if (cmark_node_get_type(s) == CMARK_NODE_ITEM) n++;
					snprintf(prefix, sizeof prefix, "%*s%d. ", indent, "", n);
				} else {
					snprintf(prefix, sizeof prefix, "%*s• ", indent, "");
				}
				md_putsz(o, prefix);
				break;
			}
			case CMARK_NODE_THEMATIC_BREAK:
				md_blank_line_above(o);
				md_putsz(o, "────────────────────────────────");
				break;
			default: {
				/* GFM extensions: table (render whole + skip) and
				 * strikethrough (a normal inline tag). */
				if (!cmark_node_get_syntax_extension(node)) break;
				if (md_node_is(node, "table")) {
					md_table(o, node);
					skip = node;
				} else if (md_node_is(node, "strikethrough")) {
					tag = "strikethrough";
				}
				break;
			}
			}
			if (tag && sp < MD_MAX_MARKS) {
				starts[sp] = md_mark(o);
				tags[sp] = tag;
				sp++;
			}
			continue;
		}

		/* EXIT: close the span BEFORE block newlines so trailing \n
		 * is not styled. */
		if (sp > 0) {
			int is_tagged = 0;
			switch (ntype) {
			case CMARK_NODE_CODE:
			case CMARK_NODE_STRONG:
			case CMARK_NODE_EMPH:
			case CMARK_NODE_LINK:
			case CMARK_NODE_IMAGE:
			case CMARK_NODE_HEADING:
			case CMARK_NODE_CODE_BLOCK:
			case CMARK_NODE_BLOCK_QUOTE:
				is_tagged = 1;
				break;
			default:
				if (cmark_node_get_syntax_extension(node) &&
				    md_node_is(node, "strikethrough"))
					is_tagged = 1;
				break;
			}
			if (is_tagged) {
				sp--;
				md_span(o, starts[sp], tags[sp]);
			}
		}

		switch (ntype) {
		case CMARK_NODE_HEADING:
			md_putsz(o, "\n\n");
			break;
		case CMARK_NODE_PARAGRAPH:
		case CMARK_NODE_CODE_BLOCK:
			md_putsz(o, "\n");
			break;
		case CMARK_NODE_LIST:
		case CMARK_NODE_THEMATIC_BREAK:
			md_blank_line_above(o);
			break;
		default:
			break;
		}
	}
	cmark_iter_free(iter);
}

/* ── script generation ── */

/* Tag appearance. Named fonts are created once and reused across renders. */
static const char *MD_TAG_SETUP =
"proc trinket_md_fonts {} {\n"
"    foreach {n spec} {\n"
"        md_b      {weight bold}\n"
"        md_i      {slant italic}\n"
"        md_bi     {weight bold slant italic}\n"
"        md_mono   {family Courier}\n"
"        md_h1     {weight bold size 1.6}\n"
"        md_h2     {weight bold size 1.3}\n"
"        md_h3     {weight bold size 1.15}\n"
"        md_h4     {weight bold size 1.05}\n"
"        md_h5     {weight bold size 0.95}\n"
"        md_h6     {weight bold size 0.9}\n"
"        md_quote  {slant italic}\n"
"    } {\n"
"        if {[lsearch -exact [font names] $n] < 0} {\n"
"            if {[string match md_mono $n]} {\n"
"                font create $n {*}[font actual TkFixedFont]\n"
"            } else {\n"
"                font create $n {*}[font actual TkDefaultFont]\n"
"            }\n"
"        }\n"
"        array set a $spec\n"
"        if {[info exists a(weight)]} { font configure $n -weight $a(weight) }\n"
"        if {[info exists a(slant)]}  { font configure $n -slant $a(slant) }\n"
"        if {[info exists a(family)]} { font configure $n -family $a(family) }\n"
"        if {[info exists a(size)]} {\n"
"            font configure $n -size "
"[expr {round([font actual TkDefaultFont -size] * $a(size))}]\n"
"        }\n"
"        array unset a\n"
"    }\n"
"}\n"
"proc trinket_md_tags {p} {\n"
"    trinket_md_fonts\n"
"    $p tag configure bold         -font md_b\n"
"    $p tag configure italic       -font md_i\n"
"    $p tag configure strikethrough -overstrike 1\n"
"    $p tag configure code         -font md_mono -background #f0f0f0\n"
"    $p tag configure codeblock    -font md_mono -background #f0f0f0 "
"-lmargin1 24 -lmargin2 24\n"
"    $p tag configure monospace    -font md_mono\n"
"    $p tag configure link         -underline 1 -foreground #0066cc\n"
"    $p tag configure heading1     -font md_h1\n"
"    $p tag configure heading2     -font md_h2\n"
"    $p tag configure heading3     -font md_h3\n"
"    $p tag configure heading4     -font md_h4\n"
"    $p tag configure heading5     -font md_h5\n"
"    $p tag configure heading6     -font md_h6\n"
"    $p tag configure blockquote   -font md_quote -lmargin1 24 -lmargin2 24\n"
"}\n";

/* Build the Tcl script that renders `source` into text widget `tkpath`.
 * Returns malloc'd script; caller frees. */
char *trinket_md_script(const char *tkpath, const char *source) {
	MdOut o;
	memset(&o, 0, sizeof o);
	trinket_sb_init(&o.text);

	if (source && *source) {
		int opts = CMARK_OPT_DEFAULT | CMARK_OPT_UNSAFE;
		cmark_gfm_core_extensions_ensure_registered();
		cmark_parser *parser = cmark_parser_new(opts);
		/* table + strikethrough only — the rest of GFM changes plain-prose
		 * rendering and is not wanted here. */
		cmark_syntax_extension *table_ext =
			cmark_find_syntax_extension("table");
		if (table_ext) cmark_parser_attach_syntax_extension(parser, table_ext);
		cmark_syntax_extension *strike_ext =
			cmark_find_syntax_extension("strikethrough");
		if (strike_ext) cmark_parser_attach_syntax_extension(parser, strike_ext);
		cmark_parser_feed(parser, source, strlen(source));
		cmark_node *doc = cmark_parser_finish(parser);
		cmark_parser_free(parser);
		if (doc) {
			md_walk(&o, doc);
			cmark_node_free(doc);
		}
	}

	TrinkSb sb;
	trinket_sb_init(&sb);
	trinket_sb_append(&sb, MD_TAG_SETUP);
	trinket_sb_appendf(&sb, "trinket_md_tags %s\n", tkpath);
	trinket_sb_appendf(&sb, "%s delete 1.0 end\n", tkpath);
	trinket_sb_appendf(&sb, "%s insert end ", tkpath);
	trinket_sb_append_quoted(&sb, o.text.buf ? o.text.buf : "");
	trinket_sb_append(&sb, "\n");
	for (size_t i = 0; i < o.nr; i++) {
		trinket_sb_appendf(&sb, "%s tag add %s 1.0+%zuc 1.0+%zuc\n",
		                   tkpath, o.ranges[i].tag,
		                   o.ranges[i].start, o.ranges[i].end);
	}

	free(o.ranges);
	trinket_sb_free(&o.text);

	/* Steal the buffer — the caller owns it. */
	char *out = sb.buf;
	sb.buf = NULL;
	trinket_sb_free(&sb);
	return out;
}

/* ── Tcl bridge ── */

/* trinket_md_render {path source} — render markdown into a text widget. */
static int cmd_md_render(ClientData ud, Tcl_Interp *interp, int argc,
                         Tcl_Obj *const argv[]) {
	(void)ud;
	if (argc != 3) {
		Tcl_WrongNumArgs(interp, 1, argv, "path source");
		return TCL_ERROR;
	}
	const char *path = Tcl_GetString(argv[1]);
	const char *source = Tcl_GetString(argv[2]);
	char *script = trinket_md_script(path, source);
	if (!script) return TCL_ERROR;
	int rc = Tcl_EvalEx(interp, script, -1, TCL_EVAL_GLOBAL);
	free(script);
	return rc;
}

void trinket_md_init(void) {
	Tcl_CreateObjCommand(g_interp, "trinket_md_render", cmd_md_render, NULL, NULL);
}
