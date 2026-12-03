/* font.c — Font scanning and classification */

#include "font.h"
#include "../../log.h"
#include <fontconfig/fontconfig.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <dirent.h>
#include <ctype.h>

const char *facade_font_type_names[FACADE_FONT_TYPE_COUNT] = {
    "led", "pixel", "mono", "sans", "serif",
    "display", "small", "cursive", "system"
};

const char *facade_font_type_descriptions[FACADE_FONT_TYPE_COUNT] = {
    "Digital displays, 7/14 segment",
    "Bitmap, retro UIs",
    "Monospace, code, terminals",
    "Clean, modern",
    "Formal, documents",
    "Headlines, titles, prominent text",
    "Footnotes, captions, tiny writing",
    "Script, handwriting",
    "Platform default"
};

static void list_grow(facade_font_list_t *list) {
    if (list->count < list->capacity) return;
    int new_cap = list->capacity ? list->capacity * 2 : 64;
    list->items = realloc(list->items, new_cap * sizeof(facade_font_info_t));
    list->capacity = new_cap;
}

static int has_ext(const char *name, const char *ext) {
    size_t nlen = strlen(name);
    size_t elen = strlen(ext);
    if (nlen <= elen) return 0;
    return strcasecmp(name + nlen - elen, ext) == 0;
}

facade_font_list_t *facade_font_scan_system(void) {
    facade_font_list_t *list = calloc(1, sizeof(*list));
    if (!list) return NULL;

    FcInit();

    FcPattern *pattern = FcPatternCreate();
    FcObjectSet *os = FcObjectSetBuild(FC_FILE, FC_FAMILY, FC_STYLE, NULL);
    FcFontSet *fs = FcFontList(NULL, pattern, os);

    if (fs) {
        for (int i = 0; i < fs->nfont; i++) {
            FcChar8 *file = NULL;
            FcChar8 *family = NULL;
            FcChar8 *style = NULL;
            FcPatternGetString(fs->fonts[i], FC_FILE, 0, &file);
            FcPatternGetString(fs->fonts[i], FC_FAMILY, 0, &family);
            FcPatternGetString(fs->fonts[i], FC_STYLE, 0, &style);

            if (!file) continue;

            list_grow(list);
            facade_font_info_t *f = &list->items[list->count];
            snprintf(f->path, sizeof(f->path), "%s", file);
            snprintf(f->family, sizeof(f->family), "%s", family ? family : "Unknown");
            snprintf(f->style, sizeof(f->style), "%s", style ? style : "Regular");
            list->count++;
        }
        FcFontSetDestroy(fs);
    }

    FcPatternDestroy(pattern);
    FcObjectSetDestroy(os);

    log_info("font: scanned %d system fonts", list->count);
    return list;
}

int facade_font_scan_dir(facade_font_list_t *list, const char *dir) {
    if (!list || !dir) return -1;

    DIR *d = opendir(dir);
    if (!d) {
        log_warn("font: cannot open dir %s", dir);
        return -1;
    }

    int added = 0;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (!has_ext(ent->d_name, ".ttf") && !has_ext(ent->d_name, ".otf"))
            continue;

        char path[512];
        snprintf(path, sizeof(path), "%s/%s", dir, ent->d_name);

        list_grow(list);
        facade_font_info_t *f = &list->items[list->count];
        snprintf(f->path, sizeof(f->path), "%s", path);
        snprintf(f->family, sizeof(f->family), "%s", ent->d_name);
        f->style[0] = '\0';
        list->count++;
        added++;
    }

    closedir(d);
    log_info("font: scanned %d fonts from %s", added, dir);
    return added;
}

void facade_font_list_free(facade_font_list_t *list) {
    if (!list) return;
    free(list->items);
    free(list);
}

static int name_contains(const char *haystack, const char *needle) {
    return strcasestr(haystack, needle) != NULL;
}

const char *facade_font_classify(const char *family, const char *style) {
    char buf[256];
    snprintf(buf, sizeof(buf), "%s %s", family ? family : "", style ? style : "");

    if (name_contains(buf, "Mono") || name_contains(buf, "Console") || name_contains(buf, "Code"))
        return "mono";
    if (name_contains(buf, "LCD") || name_contains(buf, "LED") || name_contains(buf, "Segment"))
        return "led";
    if (name_contains(buf, "Pixel") || name_contains(buf, "Bitmap") || name_contains(buf, "8x8"))
        return "pixel";
    if (name_contains(buf, "Script") || name_contains(buf, "Cursive") || name_contains(buf, "Hand"))
        return "cursive";
    if (name_contains(buf, "Small") || name_contains(buf, "Compact") || name_contains(buf, "Thin"))
        return "small";
    if (name_contains(buf, "Serif"))
        return "serif";

    return "sans";
}
