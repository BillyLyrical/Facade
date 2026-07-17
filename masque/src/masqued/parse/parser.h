#ifndef MASQUE_PARSER_H
#define MASQUE_PARSER_H

#include <stdint.h>
#include <stddef.h>
#include "opcodes.h"

/* Value types for property data (matches TAG_* in opcodes.h) */
typedef enum {
	MASQUE_VAL_NONE    = 0,
	MASQUE_VAL_STRING  = 1,
	MASQUE_VAL_INT     = 2,
	MASQUE_VAL_FLOAT   = 3,
	MASQUE_VAL_BOOL    = 4,
	MASQUE_VAL_BINDING = -5,
} masque_val_type_t;

/* A property value */
typedef struct {
	masque_val_type_t type;
	union {
		int64_t i;
		double   f;
		uint8_t  b;
		char    *s;
		struct {
			char var_name[64];
			int has_default;
			masque_val_type_t default_type;
			union {
				int64_t i;
				double   f;
				uint8_t  b;
				char    *s;
			} default_val;
		} binding;
	} as;
} MasqueValue;

/* A single property: opcode + value + source position */
typedef struct {
	int32_t     opcode;
	MasqueValue val;
	int         line;
	int         col;
	uint32_t    node_idx;
} MasqueProperty;

#define MASQUE_NODE_UNASSIGNED 0xFFFFFFFF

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
} MasqueNode;

/* The complete parse tree — flat arrays, no pointer chasing */
typedef struct {
	MasqueNode     *nodes;
	uint32_t        node_count;
	uint32_t        node_cap;

	MasqueProperty *props;
	uint32_t        prop_count;
	uint32_t        prop_cap;

	uint32_t       *children;
	uint32_t        child_cap;
	uint32_t        child_count;

	uint32_t        root_idx;
} MasqueTree;

/* --- Pass 1: Parse --- */

MasqueTree *masque_parse(const char *source, const char *app_name,
                         const char **err_msg, int *err_line, int *err_col);
void        masque_tree_free(MasqueTree *tree);

/* --- Pass 2: Macro Expansion --- */

MasqueTree *masque_expand_macros(MasqueTree *tree,
                                 const char **err_msg, int *err_line, int *err_col);

/* --- Pass 3: Validate --- */

typedef struct {
	int         line;
	int         col;
	const char *msg;
} MasqueError;

typedef struct {
	MasqueError *errors;
	uint32_t     count;
} MasqueErrorList;

MasqueErrorList masque_validate(const MasqueTree *tree);
void            masque_error_free(MasqueErrorList errors);

/* --- Translation pass (between validate and emit) --- */

typedef const char *(*TranslationLookupFn)(const char *source_lang,
                                           const char *target_lang,
                                           const char *string,
                                           void *ud);

MasqueTree *masque_translate(MasqueTree *tree,
                             const char *source_lang,
                             const char *target_lang,
                             TranslationLookupFn lookup,
                             void *ud);

/* --- Pass 3: Emit --- */

typedef struct {
	uint8_t *bytes;
	uint32_t size;
} MasqueStream;

MasqueStream masque_emit(MasqueTree *tree);
void         masque_stream_free(MasqueStream stream);

/* --- Macro serialization (AST fragments for DB storage) --- */

/* WIDGET_UNRESOLVED (-5) is now in opcodes.h from the spec pipeline. */

uint8_t   *macro_serialize(const MasqueTree *tree, uint32_t *out_size);
MasqueTree *macro_deserialize(const uint8_t *data, uint32_t size);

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
                                   const MasqueTree *ast);
const MacroDef *macro_registry_lookup(const MacroRegistry *reg, const char *name);

/* --- Macro expansion (clone + substitute + splice) --- */

MasqueTree *macro_expand(const MacroDef *macro,
                         const char **param_values, uint32_t param_count);

int macro_splice(MasqueTree *tree, uint32_t call_node_idx,
                 const MasqueTree *expanded);

int macro_expand_and_splice(MacroRegistry *registry,
                            MasqueTree *tree, uint32_t call_node_idx,
                            const char *macro_name,
                            const char **param_values, uint32_t param_count,
                            const char **expansion_stack, uint32_t stack_depth);

#endif /* MASQUE_PARSER_H */
