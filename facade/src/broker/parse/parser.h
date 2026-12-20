#ifndef FACADE_PARSER_H
#define FACADE_PARSER_H

#include <stdint.h>
#include <stddef.h>
#include "opcodes.h"

/* Value types for property data (matches TAG_* in opcodes.h) */
typedef enum {
	FACADE_VAL_NONE    = 0,
	FACADE_VAL_STRING  = 1,
	FACADE_VAL_INT     = 2,
	FACADE_VAL_FLOAT   = 3,
	FACADE_VAL_BOOL    = 4,
	FACADE_VAL_BINDING = -5,
} facade_val_type_t;

/* A property value */
typedef struct {
	facade_val_type_t type;
	union {
		int64_t i;
		double   f;
		uint8_t  b;
		char    *s;
		struct {
			char var_name[64];
			int has_default;
			facade_val_type_t default_type;
			union {
				int64_t i;
				double   f;
				uint8_t  b;
				char    *s;
			} default_val;
		} binding;
	} as;
} FacadeValue;

/* A single property: opcode + value + source position */
typedef struct {
	int32_t     opcode;
	FacadeValue val;
	int         line;
	int         col;
	uint32_t    node_idx;
} FacadeProperty;

#define FACADE_NODE_UNASSIGNED 0xFFFFFFFF

/* A single node in the AST (flat array, index-based navigation) */
typedef struct {
	int32_t     opcode;
	uint32_t    node_id;
	int         line;
	int         col;
	uint32_t    prop_start;
	uint32_t    prop_count;
	uint32_t    child_start;
	uint32_t    child_count;
} FacadeNode;

/* The complete parse tree — flat arrays, no pointer chasing */
typedef struct {
	FacadeNode     *nodes;
	uint32_t        node_count;
	uint32_t        node_cap;

	FacadeProperty *props;
	uint32_t        prop_count;
	uint32_t        prop_cap;

	uint32_t       *children;
	uint32_t        child_cap;
	uint32_t        child_count;

	uint32_t        root_idx;
} FacadeTree;

/* --- Pass 1: Parse --- */

FacadeTree *facade_parse(const char *source, const char *app_name,
                         const char **err_msg, int *err_line, int *err_col);
void        facade_tree_free(FacadeTree *tree);

/* Topology: one window = one surface. Count top-level Window/Dialog
 * children under App (after parse+macro expand). 0 = none (caller treats
 * as one surface). Isolate keeps only window #index for emit. */
uint32_t facade_blueprint_window_count(const char *source, const char *app_name);
void     facade_tree_isolate_window(FacadeTree *tree, uint32_t window_index);

/* Declared Window[title(...)] of top-level window #window_index.
 * Newly allocated string (caller frees), or NULL if missing.
 * Parse-only like window_count: @keys survive as "@key", Var bindings
 * yield their string default if present. Runtime title changes are
 * deliberately not tracked — this is the stable declared identity. */
char *facade_blueprint_window_title(const char *source, const char *app_name,
                                    uint32_t window_index);

/* --- Pass 2: Macro Expansion --- */

FacadeTree *facade_expand_macros(FacadeTree *tree,
                                 const char **err_msg, int *err_line, int *err_col);

/* --- Pass 3: Validate --- */

typedef struct {
	int         line;
	int         col;
	const char *msg;
} FacadeError;

typedef struct {
	FacadeError *errors;
	uint32_t     count;
} FacadeErrorList;

FacadeErrorList facade_validate(const FacadeTree *tree);
void            facade_error_free(FacadeErrorList errors);

/* --- Translation pass (between validate and emit) --- */

typedef const char *(*TranslationLookupFn)(const char *source_lang,
                                           const char *target_lang,
                                           const char *string,
                                           void *ud);

FacadeTree *facade_translate(FacadeTree *tree,
                             const char *source_lang,
                             const char *target_lang,
                             TranslationLookupFn lookup,
                             void *ud);

/* --- Pass 3: Emit --- */

typedef struct {
	uint8_t *bytes;
	uint32_t size;
} FacadeStream;

FacadeStream facade_emit(FacadeTree *tree);
void         facade_stream_free(FacadeStream stream);

/* --- Macro serialization (AST fragments for DB storage) --- */

/* WIDGET_UNRESOLVED (-5) is now in opcodes.h from the spec pipeline. */

uint8_t   *macro_serialize(const FacadeTree *tree, uint32_t *out_size);
FacadeTree *macro_deserialize(const uint8_t *data, uint32_t size);

/* --- Macro registry (name → definition lookup) --- */

typedef struct {
	char        name[64];
	char       *param_names[16];
	uint32_t    param_count;
	uint8_t    *ast_data;      /* serialized AST fragment */
	uint32_t    ast_size;
} MacroDef;

typedef struct {
	MacroDef   *defs;
	uint32_t    count;
	uint32_t    cap;
} MacroRegistry;

MacroRegistry *macro_registry_new(void);
void           macro_registry_free(MacroRegistry *reg);

int             macro_registry_add(MacroRegistry *reg, const char *name,
                                   const char **param_names, uint32_t param_count,
                                   const FacadeTree *ast);
const MacroDef *macro_registry_lookup(const MacroRegistry *reg, const char *name);

/* --- Macro expansion (clone + substitute + splice) --- */

FacadeTree *macro_expand(const MacroDef *macro,
                         const char **param_values, uint32_t param_count);

int macro_splice(FacadeTree *tree, uint32_t call_node_idx,
                 const FacadeTree *expanded);

int macro_expand_and_splice(MacroRegistry *registry,
                            FacadeTree *tree, uint32_t call_node_idx,
                            const char *macro_name,
                            const char **param_values, uint32_t param_count,
                            const char **expansion_stack, uint32_t stack_depth);

#endif /* FACADE_PARSER_H */
