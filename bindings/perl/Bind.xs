#include "EXTERN.h"
#include "perl.h"
#include "XSUB.h"
#include <bind.h>
#include <stdlib.h>
#include <string.h>

typedef masque_bind_t * Masque__Bind;

/* --- Callback context --- */

typedef struct {
	SV *signal_cb;
	SV *var_cb;
	SV *var_all_cb;
	SV *crashed_cb;
} perl_ctx_t;

/* Global registry: pointer → context */
#define CTX_HASH_SIZE 64
static struct { void *key; perl_ctx_t *val; } ctx_table[CTX_HASH_SIZE];

static perl_ctx_t *ctx_find(void *key) {
	unsigned h = ((uintptr_t)key) % CTX_HASH_SIZE;
	for (int i = 0; i < CTX_HASH_SIZE; i++) {
		unsigned idx = (h + i) % CTX_HASH_SIZE;
		if (ctx_table[idx].key == key) return ctx_table[idx].val;
		if (!ctx_table[idx].key) return NULL;
	}
	return NULL;
}

static void ctx_set(void *key, perl_ctx_t *val) {
	unsigned h = ((uintptr_t)key) % CTX_HASH_SIZE;
	for (int i = 0; i < CTX_HASH_SIZE; i++) {
		unsigned idx = (h + i) % CTX_HASH_SIZE;
		if (ctx_table[idx].key == key || !ctx_table[idx].key) {
			ctx_table[idx].key = key;
			ctx_table[idx].val = val;
			return;
		}
	}
}

static void ctx_remove(void *key) {
	unsigned h = ((uintptr_t)key) % CTX_HASH_SIZE;
	for (int i = 0; i < CTX_HASH_SIZE; i++) {
		unsigned idx = (h + i) % CTX_HASH_SIZE;
		if (ctx_table[idx].key == key) {
			ctx_table[idx].key = NULL;
			free(ctx_table[idx].val);
			ctx_table[idx].val = NULL;
			return;
		}
	}
}

/* --- C callback trampolines --- */

static void trampoline_signal(masque_bind_t *b, const char *name,
                               uint8_t type, const void *val,
                               uint16_t val_len, void *ud) {
	dTHX;
	perl_ctx_t *ctx = ctx_find(b);
	if (!ctx || !ctx->signal_cb) return;

	dSP;
	ENTER;
	SAVETMPS;
	PUSHMARK(SP);
	EXTEND(SP, 3);
	mPUSHp(name, strlen(name));
	mPUSHu(type);
	mPUSHp(val, val_len);
	PUTBACK;
	call_sv(ctx->signal_cb, G_DISCARD);
	FREETMPS;
	LEAVE;
}

static void trampoline_var(masque_bind_t *b, const char *name,
                            uint8_t type, const void *val,
                            uint16_t val_len, void *ud) {
	dTHX;
	perl_ctx_t *ctx = ctx_find(b);
	if (!ctx || !ctx->var_cb) return;

	dSP;
	ENTER;
	SAVETMPS;
	PUSHMARK(SP);
	EXTEND(SP, 3);
	mPUSHp(name, strlen(name));
	mPUSHu(type);
	mPUSHp(val, val_len);
	PUTBACK;
	call_sv(ctx->var_cb, G_DISCARD);
	FREETMPS;
	LEAVE;
}

static void trampoline_var_all(masque_bind_t *b, const char *name,
                                uint8_t type, const void *val,
                                uint16_t val_len, void *ud) {
	dTHX;
	perl_ctx_t *ctx = ctx_find(b);
	if (!ctx || !ctx->var_all_cb) return;

	dSP;
	ENTER;
	SAVETMPS;
	PUSHMARK(SP);
	EXTEND(SP, 3);
	mPUSHp(name, strlen(name));
	mPUSHu(type);
	mPUSHp(val, val_len);
	PUTBACK;
	call_sv(ctx->var_all_cb, G_DISCARD);
	FREETMPS;
	LEAVE;
}

static void trampoline_crashed(masque_bind_t *b, void *ud) {
	dTHX;
	perl_ctx_t *ctx = ctx_find(b);
	if (!ctx || !ctx->crashed_cb) return;

	dSP;
	ENTER;
	SAVETMPS;
	PUSHMARK(SP);
	PUTBACK;
	call_sv(ctx->crashed_cb, G_DISCARD);
	FREETMPS;
	LEAVE;
}

MODULE = Masque::Bind	PREFIX = masque_bind_

Masque::Bind
masque_bind_connect(uri)
	const char *uri
	CODE:
		RETVAL = masque_bind_connect(uri);
		if (!RETVAL) XSRETURN_UNDEF;
		perl_ctx_t *ctx = calloc(1, sizeof(*ctx));
		ctx_set(RETVAL, ctx);
	OUTPUT:
		RETVAL

void
masque_bind_disconnect(b)
	Masque::Bind b
	CODE:
		masque_bind_disconnect(b);
		perl_ctx_t *ctx = ctx_find(b);
		if (ctx) {
			if (ctx->signal_cb) SvREFCNT_dec(ctx->signal_cb);
			if (ctx->var_cb) SvREFCNT_dec(ctx->var_cb);
			if (ctx->var_all_cb) SvREFCNT_dec(ctx->var_all_cb);
			if (ctx->crashed_cb) SvREFCNT_dec(ctx->crashed_cb);
		}
		ctx_remove(b);

int
masque_bind_fd(b)
	Masque::Bind b
	CODE:
		RETVAL = masque_bind_fd(b);
	OUTPUT:
		RETVAL

int
masque_bind_hello(b, app_name, is_admin=0)
	Masque::Bind b
	const char *app_name
	int is_admin
	CODE:
		RETVAL = masque_bind_hello(b, app_name, is_admin);
	OUTPUT:
		RETVAL

int
masque_bind_register(b, bp, facade=NULL)
	Masque::Bind b
	const char *bp
	const char *facade
	CODE:
		RETVAL = masque_bind_register(b, bp, facade);
	OUTPUT:
		RETVAL

int
masque_bind_on_signal(b, name, cb)
	Masque::Bind b
	const char *name
	SV *cb
	CODE:
		if (!SvROK(cb) || SvTYPE(SvRV(cb)) != SVt_PVCV)
			croak("cb must be a code reference");
		perl_ctx_t *ctx = ctx_find(b);
		if (!ctx) croak("bind object has no context");
		if (ctx->signal_cb) SvREFCNT_dec(ctx->signal_cb);
		ctx->signal_cb = SvREFCNT_inc(cb);
		RETVAL = masque_bind_on_signal(b, name, trampoline_signal, NULL);
	OUTPUT:
		RETVAL

int
masque_bind_on_var(b, name, cb)
	Masque::Bind b
	const char *name
	SV *cb
	CODE:
		if (!SvROK(cb) || SvTYPE(SvRV(cb)) != SVt_PVCV)
			croak("cb must be a code reference");
		perl_ctx_t *ctx = ctx_find(b);
		if (!ctx) croak("bind object has no context");
		if (ctx->var_cb) SvREFCNT_dec(ctx->var_cb);
		ctx->var_cb = SvREFCNT_inc(cb);
		RETVAL = masque_bind_on_var(b, name, trampoline_var, NULL);
	OUTPUT:
		RETVAL

int
masque_bind_on_var_all(b, cb)
	Masque::Bind b
	SV *cb
	CODE:
		if (!SvROK(cb) || SvTYPE(SvRV(cb)) != SVt_PVCV)
			croak("cb must be a code reference");
		perl_ctx_t *ctx = ctx_find(b);
		if (!ctx) croak("bind object has no context");
		if (ctx->var_all_cb) SvREFCNT_dec(ctx->var_all_cb);
		ctx->var_all_cb = SvREFCNT_inc(cb);
		RETVAL = masque_bind_on_var_all(b, trampoline_var_all, NULL);
	OUTPUT:
		RETVAL

int
masque_bind_on_face_crashed(b, cb)
	Masque::Bind b
	SV *cb
	CODE:
		if (!SvROK(cb) || SvTYPE(SvRV(cb)) != SVt_PVCV)
			croak("cb must be a code reference");
		perl_ctx_t *ctx = ctx_find(b);
		if (!ctx) croak("bind object has no context");
		if (ctx->crashed_cb) SvREFCNT_dec(ctx->crashed_cb);
		ctx->crashed_cb = SvREFCNT_inc(cb);
		RETVAL = masque_bind_on_face_crashed(b, trampoline_crashed, NULL);
	OUTPUT:
		RETVAL

int
masque_bind_send_signal_string(b, name, val)
	Masque::Bind b
	const char *name
	const char *val
	CODE:
		RETVAL = masque_bind_send_signal_string(b, name, val);
	OUTPUT:
		RETVAL

int
masque_bind_send_signal_int(b, name, val)
	Masque::Bind b
	const char *name
	int32_t val
	CODE:
		RETVAL = masque_bind_send_signal_int(b, name, val);
	OUTPUT:
		RETVAL

int
masque_bind_send_signal_none(b, name)
	Masque::Bind b
	const char *name
	CODE:
		RETVAL = masque_bind_send_signal_none(b, name);
	OUTPUT:
		RETVAL

int
masque_bind_send_var_string(b, name, val)
	Masque::Bind b
	const char *name
	const char *val
	CODE:
		RETVAL = masque_bind_send_var_string(b, name, val);
	OUTPUT:
		RETVAL

int
masque_bind_send_var_int(b, name, val)
	Masque::Bind b
	const char *name
	int32_t val
	CODE:
		RETVAL = masque_bind_send_var_int(b, name, val);
	OUTPUT:
		RETVAL

int
masque_bind_send_var_bool(b, name, val)
	Masque::Bind b
	const char *name
	int val
	CODE:
		RETVAL = masque_bind_send_var_bool(b, name, val);
	OUTPUT:
		RETVAL

int
masque_bind_poll(b, timeout_ms=100)
	Masque::Bind b
	int timeout_ms
	CODE:
		RETVAL = masque_bind_poll(b, timeout_ms);
	OUTPUT:
		RETVAL

int
masque_bind_drain(b)
	Masque::Bind b
	CODE:
		RETVAL = masque_bind_drain(b);
	OUTPUT:
		RETVAL

const char *
masque_bind_error_string(err)
	int err
	CODE:
		RETVAL = masque_bind_error_string(err);
	OUTPUT:
		RETVAL
