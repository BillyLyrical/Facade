#ifndef MASQUE_FONT_H
#define MASQUE_FONT_H

typedef struct {
    char path[512];
    char family[128];
    char style[64];
} masque_font_info_t;

typedef struct {
    masque_font_info_t *items;
    int count;
    int capacity;
} masque_font_list_t;

/* Scan system fonts via fontconfig */
masque_font_list_t *masque_font_scan_system(void);

/* Scan a directory for .ttf/.otf files */
int masque_font_scan_dir(masque_font_list_t *list, const char *dir);

/* Free a font list */
void masque_font_list_free(masque_font_list_t *list);

/* Classify a font into one of the 9 types by name heuristic */
const char *masque_font_classify(const char *family, const char *style);

/* The 9 standard font type names */
#define MASQUE_FONT_TYPE_COUNT 9
extern const char *masque_font_type_names[MASQUE_FONT_TYPE_COUNT];
extern const char *masque_font_type_descriptions[MASQUE_FONT_TYPE_COUNT];

#endif /* MASQUE_FONT_H */
