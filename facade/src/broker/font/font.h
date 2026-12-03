#ifndef FACADE_FONT_H
#define FACADE_FONT_H

typedef struct {
    char path[512];
    char family[128];
    char style[64];
} facade_font_info_t;

typedef struct {
    facade_font_info_t *items;
    int count;
    int capacity;
} facade_font_list_t;

/* Scan system fonts via fontconfig */
facade_font_list_t *facade_font_scan_system(void);

/* Scan a directory for .ttf/.otf files */
int facade_font_scan_dir(facade_font_list_t *list, const char *dir);

/* Free a font list */
void facade_font_list_free(facade_font_list_t *list);

/* Classify a font into one of the 9 types by name heuristic */
const char *facade_font_classify(const char *family, const char *style);

/* The 9 standard font type names */
#define FACADE_FONT_TYPE_COUNT 9
extern const char *facade_font_type_names[FACADE_FONT_TYPE_COUNT];
extern const char *facade_font_type_descriptions[FACADE_FONT_TYPE_COUNT];

#endif /* FACADE_FONT_H */
