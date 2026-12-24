/* style.h — trinket: facade-kv stylesheet → ttk theme + colours */
#ifndef TRINKET_STYLE_H
#define TRINKET_STYLE_H

#include "trinket.h"

/* Resolve styles/ next to the binary (dandy find_docroot pattern).
 * Call once after argv is known. 0 = dir found. */
int trinket_style_init(const char *argv0);

/* on_config / NEW_SURFACE style payload. FACADE_KV applies theme + colours;
 * CSS is logged and ignored (Tk has no CSS engine). */
void trinket_stylesheet_apply(TrinkSurface *surf, uint8_t dialect,
                              const char *content, uint32_t len);

#endif
