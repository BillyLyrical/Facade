#ifndef PEWTER_STYLE_H
#define PEWTER_STYLE_H

#include <stddef.h>
#include <stdint.h>

/* Pewter stylesheet: a tiny CSS-like text file.
 *
 *   :root { fg: white; bg: black }
 *   Label { fg: gray }
 *   Title { fg: bright-cyan; bold }
 *   Button { fg: white; bg: blue }
 *   Button:active { bg: bright-blue }
 *   Entry:focus { bg: cyan }
 *
 * Selectors map onto newt coloursets. Unknown rules are ignored.
 * Each face owns its style dialect (writing_facades.md) — this is
 * pewter's, not GTK CSS.
 */

typedef struct {
	char selector[64];
	char fg[24];
	char bg[24];
	int  bold;
	int  dim;
	int  has_fg, has_bg;
} PewStyleRule;

#define PEW_STYLE_MAX_RULES 32

typedef struct {
	PewStyleRule rules[PEW_STYLE_MAX_RULES];
	int count;
} PewStyle;

/* Parse CSS-like content (len bytes, not necessarily NUL-terminated). */
void pew_style_parse(PewStyle *st, const char *content, size_t len);

/* Push rules into newt coloursets. Call after newtInit. */
void pew_style_apply(const PewStyle *st);

/* Facade-KV dialect: root fg/bg if present, else log-and-ignore. */
void pew_style_apply_kv(const char *content, size_t len);

/* Resolve a newt colourset to RGB 0xRRGGBB via the stylesheet names we
 * applied. Returns 0 on success; unknown coloursets fall back to
 * root/default (white on black). Capture raster uses this so PNG
 * colours match what CSS promised — never slang's opaque palette. */
int pew_colorset_rgb(int cs, uint32_t *fg, uint32_t *bg);

#endif
