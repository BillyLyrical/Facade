#ifndef RAPTURE_H
#define RAPTURE_H

#include <stdint.h>
#include <stddef.h>

#define RAPTURE_MAX_WIDGETS 256
#define RAPTURE_MAX_CHILDREN 64
#define RAPTURE_MAX_PROPS 16
#define RAPTURE_MAX_STR 256

typedef struct {
	uint32_t id;
	int32_t type;
	struct {
		int32_t key;
		uint8_t type;
		union { int64_t i; double f; uint8_t b; char s[RAPTURE_MAX_STR]; } val;
	} props[RAPTURE_MAX_PROPS];
	int prop_count;
	uint32_t children[RAPTURE_MAX_CHILDREN];
	int child_count;
} RaptureWidget;

typedef struct {
	RaptureWidget widgets[RAPTURE_MAX_WIDGETS];
	int count;
	uint32_t root_id;
} RaptureTree;

void rapture_tree_init(RaptureTree *tree);
RaptureWidget *rapture_add(RaptureTree *tree, uint32_t id, int32_t type);
RaptureWidget *rapture_find(RaptureTree *tree, uint32_t id);

void rapture_set_str(RaptureWidget *w, int32_t key, const char *val);
void rapture_set_int(RaptureWidget *w, int32_t key, int64_t val);
void rapture_set_bool(RaptureWidget *w, int32_t key, uint8_t val);

const char *rapture_get_str(const RaptureWidget *w, int32_t key, const char *def);
int64_t      rapture_get_int(const RaptureWidget *w, int32_t key, int64_t def);
uint8_t      rapture_get_bool(const RaptureWidget *w, int32_t key, uint8_t def);

#endif
